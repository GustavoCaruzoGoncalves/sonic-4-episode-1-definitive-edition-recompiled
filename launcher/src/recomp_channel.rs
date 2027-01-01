//! Recomp Achievements: tells RecompLauncher which trophies of the game are earned.
//! It gives an address in `RL_SESSION` when it starts the program; without it, nothing
//! here runs. Each line of the channel is one JSON object. See docs/RECOMPLAUNCHER.md.
//!
//! The game goes on keeping its trophies by itself. This only reads the file they are in.

use crate::catalog::InstalledGameRecord;
use crate::config::LauncherConfig;
use crate::trophies;
use std::collections::BTreeSet;
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, Once};
use std::time::{Duration, Instant};

const GAME: &str = "sonic-4-episode-1-definitive-edition-recompiled";
const POLL: Duration = Duration::from_millis(400);
const RETRY: Duration = Duration::from_secs(2);

/// The launcher shows the messages about trophies, so the game does not.
static QUIET: AtomicBool = AtomicBool::new(false);
static PLAY: Mutex<Option<Play>> = Mutex::new(None);

#[derive(Clone, Default)]
struct Play {
    user_data: PathBuf,
    /// Earned before this start of the game.
    before: BTreeSet<u32>,
    casual: Option<&'static str>,
}

/// Connects in the background, once in the life of the program.
pub fn start() {
    static ONCE: Once = Once::new();
    let Some(address) = address() else { return };
    ONCE.call_once(|| {
        let _ = std::thread::Builder::new().name("recomp achievements".into()).spawn(move || loop {
            if let Ok(line) = open(&address) {
                let _ = talk(line);
            }
            std::thread::sleep(RETRY);
        });
    });
}

fn address() -> Option<String> {
    #[cfg(target_os = "android")]
    let found = crate::platform::recomplauncher_session();
    #[cfg(not(target_os = "android"))]
    let found = std::env::var("RL_SESSION").ok();
    found.filter(|a| !a.is_empty())
}

/// The game starts now. `casual`: why its trophies cannot count as ranked.
pub fn play(user_data: &Path, casual: Option<&'static str>) {
    if address().is_none() {
        return;
    }
    let before = trophies::peek(user_data).unwrap_or_default();
    if let Ok(mut p) = PLAY.lock() {
        *p = Some(Play { user_data: user_data.into(), before, casual });
    }
}

/// [`play`] with what the launcher knows. True: the game must not show its own messages.
pub fn game_starts(record: &InstalledGameRecord, config: &LauncherConfig, user_data: Option<PathBuf>) -> bool {
    let folder = user_data.unwrap_or_else(|| {
        crate::platform::prepared::state_dir(Path::new(&record.prepared_dir)).join("gamedata")
    });
    let gameplay = &config.global_input.gameplay;
    let physics = (gameplay.physics != crate::gameplay::Physics::Original).then_some("changed physics");
    play(&folder, gameplay.beta_levels.then_some("beta levels").or(physics));
    quiet(Duration::from_millis(1500))
}

/// Something that is only known once the game is prepared: its trophies are not ranked.
pub fn casual(why: &'static str) {
    if let Some(play) = PLAY.lock().ok().as_mut().and_then(|p| p.as_mut()) {
        play.casual.get_or_insert(why);
    }
}

/// Whether the launcher shows the messages. It says so right after the connection, so a
/// program that starts the game at once gives it a moment.
pub fn quiet(wait: Duration) -> bool {
    let end = Instant::now() + if address().is_some() { wait } else { Duration::ZERO };
    while !QUIET.load(Ordering::Relaxed) && Instant::now() < end {
        std::thread::sleep(Duration::from_millis(20));
    }
    QUIET.load(Ordering::Relaxed)
}

/// What is still to be said about the trophies of `play`, in order.
fn news(play: &Play, earned: &BTreeSet<u32>, said: &mut BTreeSet<u32>) -> Vec<String> {
    earned
        .iter()
        .filter(|id| said.insert(**id))
        .map(|id| match play.before.contains(id) {
            true => format!(r#"{{"t":"native","id":{id},"earlier":true}}"#),
            false => format!(r#"{{"t":"native","id":{id}}}"#),
        })
        .collect()
}

fn talk(mut line: Box<dyn Line>) -> io::Result<()> {
    let say = |line: &mut Box<dyn Line>, text: &str| line.write_all(format!("{text}\n").as_bytes());
    say(
        &mut line,
        &format!(r#"{{"t":"hello","sdk":1,"console":"ps3","memory":false,"game":"{GAME}","version":"{}"}}"#, env!("CARGO_PKG_VERSION")),
    )?;
    let (mut said, mut folder, mut casual) = (BTreeSet::new(), PathBuf::new(), None);
    let (mut got, mut chunk) = (Vec::new(), [0u8; 4096]);
    loop {
        match line.receive(&mut chunk) {
            Ok(0) => return Ok(()),
            Ok(n) => {
                got.extend_from_slice(&chunk[..n]);
                while let Some(end) = got.iter().position(|b| *b == b'\n') {
                    let one: Vec<u8> = got.drain(..=end).collect();
                    let kind = serde_json::from_slice::<serde_json::Value>(&one).ok();
                    if kind.is_some_and(|v| v["t"] == "quiet") {
                        QUIET.store(true, Ordering::Relaxed);
                    }
                }
                if got.len() > 1 << 20 {
                    got.clear();
                }
                continue;
            }
            Err(e) if matches!(e.kind(), io::ErrorKind::WouldBlock | io::ErrorKind::TimedOut) => {}
            Err(e) => return Err(e),
        }
        let Some(play) = PLAY.lock().ok().and_then(|p| p.clone()) else { continue };
        if folder != play.user_data {
            // Another player: what was said was about the one before.
            folder.clone_from(&play.user_data);
            said.clear();
        }
        if play.casual.is_some() && casual != play.casual {
            casual = play.casual;
            say(&mut line, &format!(r#"{{"t":"casual","reason":"{}"}}"#, casual.unwrap_or_default()))?;
        }
        if let Some(earned) = trophies::peek(&play.user_data) {
            for text in news(&play, &earned, &mut said) {
                say(&mut line, &text)?;
            }
        }
    }
}

trait Line: Write + Send {
    /// Waits for at most [`POLL`]; an error of the kind `WouldBlock` or `TimedOut` then.
    fn receive(&mut self, to: &mut [u8]) -> io::Result<usize>;
}

impl Line for std::net::TcpStream {
    fn receive(&mut self, to: &mut [u8]) -> io::Result<usize> {
        self.read(to)
    }
}

#[cfg(all(unix, not(switch)))]
impl Line for std::os::unix::net::UnixStream {
    fn receive(&mut self, to: &mut [u8]) -> io::Result<usize> {
        self.read(to)
    }
}

/// A read of a pipe would hold every write back until something arrives, so it is only
/// made when there is something.
#[cfg(windows)]
struct Pipe(std::fs::File);

#[cfg(windows)]
impl Write for Pipe {
    fn write(&mut self, b: &[u8]) -> io::Result<usize> {
        self.0.write(b)
    }
    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

#[cfg(windows)]
impl Line for Pipe {
    fn receive(&mut self, to: &mut [u8]) -> io::Result<usize> {
        use std::os::windows::io::AsRawHandle;
        let mut ready = 0u32;
        let none = std::ptr::null_mut();
        // SAFETY: the handle is open for as long as `self`, and only the count is asked for.
        let ok = unsafe {
            windows_sys::Win32::System::Pipes::PeekNamedPipe(self.0.as_raw_handle() as _, none, 0, none.cast(), &mut ready, none.cast())
        };
        if ok == 0 {
            return Err(io::Error::last_os_error());
        }
        if ready == 0 {
            std::thread::sleep(POLL);
            return Err(io::ErrorKind::WouldBlock.into());
        }
        self.0.read(to)
    }
}

/// `tcp:<port>:<key>`, a pipe on Windows, or the path of a socket.
fn open(address: &str) -> io::Result<Box<dyn Line>> {
    if let Some((port, key)) = address.strip_prefix("tcp:").and_then(|a| a.split_once(':')) {
        let port: u16 = port.parse().map_err(|_| io::ErrorKind::InvalidInput)?;
        let mut line = std::net::TcpStream::connect(("127.0.0.1", port))?;
        line.set_read_timeout(Some(POLL))?;
        line.write_all(format!("{key}\n").as_bytes())?;
        return Ok(Box::new(line));
    }
    #[cfg(windows)]
    if address.starts_with(r"\\.\pipe\") {
        return Ok(Box::new(Pipe(std::fs::OpenOptions::new().read(true).write(true).open(address)?)));
    }
    #[cfg(all(unix, not(switch)))]
    {
        let line = std::os::unix::net::UnixStream::connect(address)?;
        line.set_read_timeout(Some(POLL))?;
        return Ok(Box::new(line));
    }
    #[cfg(not(all(unix, not(switch))))]
    Err(io::ErrorKind::InvalidInput.into())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{BufRead, BufReader};

    #[test]
    fn a_trophy_is_said_once_and_an_old_one_as_old() {
        let play = Play { before: [3].into(), ..Default::default() };
        let mut said = BTreeSet::new();
        assert_eq!(news(&play, &[3, 5].into(), &mut said), [r#"{"t":"native","id":3,"earlier":true}"#, r#"{"t":"native","id":5}"#]);
        assert!(news(&play, &[3, 5].into(), &mut said).is_empty());
    }

    /// The whole way, with this test in the place of RecompLauncher.
    #[test]
    fn talks_to_a_launcher() {
        let host = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        let address = format!("tcp:{}:secret", host.local_addr().unwrap().port());
        let data = std::env::temp_dir().join(format!("s4-channel-{}", std::process::id()));
        let file = trophies::unlock_json_path(&data);
        std::fs::create_dir_all(file.parent().unwrap()).unwrap();
        std::fs::write(&file, r#"{"trophies":[{"id":0,"timestamp":1}]}"#).unwrap();
        *PLAY.lock().unwrap() = Some(Play { user_data: data.clone(), before: [0].into(), casual: Some("beta levels") });
        std::thread::spawn(move || talk(open(&address).unwrap()));

        let (mut peer, _) = host.accept().unwrap();
        peer.set_read_timeout(Some(Duration::from_secs(5))).unwrap();
        peer.write_all(b"{\"t\":\"list\",\"achievements\":[]}\n{\"t\":\"qui").unwrap();
        peer.write_all(b"et\"}\n").unwrap();
        let mut lines = BufReader::new(peer).lines().map(|l| l.unwrap());
        assert_eq!(lines.next().unwrap(), "secret");
        let hello: serde_json::Value = serde_json::from_str(&lines.next().unwrap()).unwrap();
        assert_eq!((hello["t"].as_str(), hello["console"].as_str()), (Some("hello"), Some("ps3")));
        assert_eq!(lines.next().unwrap(), r#"{"t":"casual","reason":"beta levels"}"#);
        assert_eq!(lines.next().unwrap(), r#"{"t":"native","id":0,"earlier":true}"#);
        std::fs::write(&file, r#"{"trophies":[{"id":0,"timestamp":1},{"id":7,"timestamp":2}]}"#).unwrap();
        assert_eq!(lines.next().unwrap(), r#"{"t":"native","id":7}"#);
        assert!(QUIET.load(Ordering::Relaxed));
        std::fs::remove_dir_all(&data).unwrap();
    }
}
