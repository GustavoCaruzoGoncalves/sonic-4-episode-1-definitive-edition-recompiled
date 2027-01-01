use sonic4_l10n::{amb, cpk::Cpk, mods, overlay::Content, utf::{Table, Value}};
use std::path::PathBuf;

fn cpk() -> Option<PathBuf> {
    std::env::var_os("S4_CPK").map(PathBuf::from).filter(|p| p.is_file())
}

/// Reading and writing every table of the game's sound banks gives the same bytes.
#[test]
fn sound_banks_round_trip() {
    let Some(path) = cpk() else { return };
    let mut cpk = Cpk::open(&path).unwrap();
    fn check(b: &[u8], what: &str) -> usize {
        let t = Table::read(b).unwrap();
        let mut n = 1;
        for r in &t.rows {
            for v in r {
                if let Value::Data(d) = v {
                    if d.starts_with(b"@UTF") {
                        n += check(d, what);
                    }
                }
            }
        }
        let w = t.write();
        if w != b { let at = w.iter().zip(b).position(|(a, b)| a != b); panic!("{what} {}: {} {} differ at {at:?}", String::from_utf8_lossy(&t.name), w.len(), b.len()); }
        n
    }
    for name in ["SOUND/SND_FX.CSB", "SOUND/SONICDL_SNG01.CSB"] {
        let i = cpk.find(name).unwrap();
        println!("{name}: {} tables", check(&cpk.read(i).unwrap(), name));
    }
}

/// Taking every archive of the game apart and putting it together gives the same bytes.
#[test]
fn archives_round_trip() {
    let Some(path) = cpk() else { return };
    let mut cpk = Cpk::open(&path).unwrap();
    let (mut n, mut other) = (0, vec![]);
    for i in 0..cpk.entries.len() {
        if !cpk.entries[i].path.ends_with(".AMB") { continue }
        let b = cpk.read(i).unwrap();
        let Ok(leaves) = amb::walk(&b) else { continue };
        n += 1;
        let w = amb::replace(&b, &Default::default()).unwrap_or_else(|e| panic!("{} {e} {} {:02x?}", cpk.entries[i].path, b.len(), &b[..b.len().min(96)]));
        if w != b {
            // Whatever moved, the files in it have to be the same.
            let after = amb::walk(&w).unwrap();
            assert_eq!(after.len(), leaves.len());
            for (x, y) in leaves.iter().zip(&after) {
                assert!(x.name == y.name && b[x.start..x.start + x.len] == w[y.start..y.start + y.len], "{}", x.name);
            }
            other.push(format!("{} {} {}", cpk.entries[i].path, b.len(), w.len()));
        }
    }
    println!("{n} archives, {} laid out differently: {:?}", other.len(), &other[..other.len().min(8)]);
}

fn put(p: PathBuf, b: &[u8]) {
    std::fs::create_dir_all(p.parent().unwrap()).unwrap();
    std::fs::write(p, b).unwrap();
}

/// Files at the end of an archive, and of one inside another, leave the rest as it was.
#[test]
fn archives_take_more_files() {
    let Some(path) = cpk() else { return };
    let mut cpk = Cpk::open(&path).unwrap();
    for name in ["G_COM/PLY/SON_TEX.AMB", "G_COM/CPIT/CPIT_MAIN.AMB"] {
        let i = cpk.find(name).unwrap();
        let b = cpk.read(i).unwrap();
        let old = amb::walk(&b).unwrap();
        let inside = old[0].name.rsplit_once('/').map_or("", |(f, _)| f).to_string();
        let more = [(inside.clone(), vec![("ONE.DDS".to_string(), vec![1; 100]), ("TWO.DDS".to_string(), vec![2; 33])])].into();
        let new = amb::extend(&b, &Default::default(), &more).unwrap();
        let list = amb::walk(&new).unwrap();
        assert_eq!(list.len(), old.len() + 2);
        let get = |n: &str| list.iter().find(|e| e.name == n).map(|e| &new[e.start..e.start + e.len]).unwrap();
        for e in &old {
            assert!(get(&e.name) == &b[e.start..e.start + e.len], "{}", e.name);
        }
        let at = |n: &str| if inside.is_empty() { n.to_string() } else { format!("{inside}/{n}") };
        assert_eq!((get(&at("ONE.DDS")), get(&at("TWO.DDS"))), (&[1; 100][..], &[2; 33][..]));
    }
}

/// Files for the console as they are, a folder that the game calls otherwise, and silence.
#[test]
fn what_else_a_mod_can_bring() {
    let Some(path) = cpk() else { return };
    let dir = std::env::temp_dir().join(format!("s4-mods-more-{}", std::process::id()));
    let m = dir.join("Mod");
    let mut c = Cpk::open(&path).unwrap();
    let mut get = |n: &str| { let i = c.find(n).unwrap(); c.read(i).unwrap() };
    let tex = get("G_COM/PLY/SON_TEX.AMB");
    let far = get("G_ZONE1/MAPFAR/ZONE13_MAPFAR.AMB");
    let list = amb::walk(&tex).unwrap();
    put(m.join("mod.ini"), b"");
    // Anything goes there, even what the game could not read.
    put(m.join("CONSOLE/G_COM/PLY/SON_TEX.AMB").join(&list[0].name), b"anything");
    put(m.join("console/G_COM/PLY/SSON_TEX.AMB"), &tex);
    let sky = amb::walk(&far).unwrap().into_iter().find(|e| e.name.ends_with("\\SKY_Y.DDS")).unwrap();
    let mut new = far[sky.start..sky.start + sky.len].to_vec();
    *new.last_mut().unwrap() ^= 1;
    put(m.join("G_ZONE1/MAP/ZONE13_MAPFAR.AMB/MAPFARE_TEX.AMB/SKY_Y.DDS"), &new);
    let mut none = vec![0x80, 0, 0, 0x20, 3, 18, 4, 1, 0, 0, 0xAC, 0x44, 0, 0, 0, 0, 1, 0xF4, 3, 0];
    none.resize(30, 0);
    none.extend(b"(c)CRI\x80\x01\0\x0e");
    put(m.join("SOUND/SND_FX/Synth/S4FX/S4FX017a_S2_3441_44_aif/Intro.adx"), &none);
    let (extras, report) = mods::build(&path, &[m]).unwrap();
    assert_eq!((report.used["Mod"], report.skipped.len(), report.plays), (4, 0, false), "{}", report.text());
    let new_file = |n: &str| extras.files.iter().find(|f| f.0 == n).map(|f| match &f.1 { Content::Bytes(b) => b.clone(), _ => panic!() }).unwrap();
    let b = new_file("G_COM/PLY/SON_TEX.AMB");
    let l = amb::walk(&b).unwrap();
    assert_eq!((l.len(), &b[l[0].start..l[0].start + l[0].len]), (list.len(), &b"anything"[..]));
    assert!(new_file("G_COM/PLY/SSON_TEX.AMB") == tex);
    let b = new_file("G_ZONE1/MAPFAR/ZONE13_MAPFAR.AMB");
    let e = amb::walk(&b).unwrap().into_iter().find(|e| e.name == sky.name).unwrap();
    assert!(b[e.start..e.start + e.len] == new);
    std::fs::remove_dir_all(&dir).unwrap();
}

/// A PC mod with a texture, a jingle, a song and things the console cannot use.
#[test]
fn a_mod_changes_the_game() {
    let Some(path) = cpk() else { return };
    let dir = std::env::temp_dir().join(format!("s4-mods-{}", std::process::id()));
    let (a, b) = (dir.join("Mod A"), dir.join("Mod B"));
    let mut c = Cpk::open(&path).unwrap();
    let get = |c: &mut Cpk, n: &str| { let i = c.find(n).unwrap(); c.read(i).unwrap() };
    let tex = get(&mut c, "G_COM/PLY/SON_TEX.AMB");
    let leaf = |b: &[u8], n: usize| { let l = &amb::walk(b).unwrap()[n]; (l.name.clone(), b[l.start..l.start + l.len].to_vec()) };
    let (first, mut one) = leaf(&tex, 0);
    let (second, _) = leaf(&tex, 1);
    let at = one.len() - 1;
    one[at] ^= 1;
    put(a.join("mod.ini"), b"\xef\xbb\xbfName=First mod\r\nAuthor = Somebody\r\n");
    put(a.join("G_COM/PLY/SON_TEX.AMB_extracted").join(&first), &one);
    put(a.join("G_COM/PLY/SON_TEX.AMB").join(&second), b"broken");
    put(a.join("G_COM/PLY/SON_MDL.AMB/SONIC.ZNO"), b"NZIF");
    put(a.join("G_COM/PLY/SON_TEX.AMB/NOT_THERE.DDS"), &one);
    put(a.join("NNSTDSHADER/SHADER.AMB/1.VSH"), b"shader");
    put(a.join("NNSTDSHADER/SHADER.AMB/2.PSH"), b"shader");
    let mut two = one.clone();
    two[at] ^= 2;
    put(b.join("Mod.ini"), b"");
    put(b.join("g_com/ply/son_tex").join(&first), &two);
    // The first jingle becomes the first half of the title song, and that one the emerald song.
    let mut songs = Cpk::inside(&path, &c, "SOUND/SONICDL_SNG01.CPK").unwrap();
    let title = "Synth/materials/S4EP1_12_Title_Mixed4816_wav.aax";
    let short = "Synth/materials/SNG_EMERALD_AIF.aax";
    let sound = |b: &[u8]| { let t = Table::read(b).unwrap(); let Value::Data(d) = &t.rows[0][t.column("data").unwrap()] else { panic!() }; d.clone() };
    let emerald = sound(&get(&mut songs, short));
    put(b.join("SOUND/SONICDL_SNG01").join(title).join("intro.adx"), &emerald);
    put(b.join("SOUND/SONICDL_SNG01").join(title).join("Loop.adx"), &emerald);
    put(b.join("SOUND/SND_FX/Synth/S4FX/S4FX017a_S2_3441_44_aif/Intro.adx"), &emerald);
    put(b.join("SOUND/SND_FX/Synth/S4FX/S4FX016a_S2_645F_44_aif/Intro.adx"), b"RIFF");

    let list = mods::list(&dir);
    assert_eq!(list.iter().map(|m| (m.folder.as_str(), m.name.as_str(), m.author.as_str())).collect::<Vec<_>>(),
        [("Mod A", "First mod", "Somebody"), ("Mod B", "Mod B", "")]);
    let order = [b.clone(), a.clone()];
    let (extras, report) = mods::build(&path, &order).unwrap();
    println!("{}", report.text());
    assert_eq!(mods::Report::parse(&report.text()).text(), report.text());
    // The texture of A lost to the one of B, so only what A alone has is told of it.
    assert_eq!((report.used.get("Mod A"), report.used["Mod B"]), (None, 4));
    let why = |m: &str| report.skipped[m].iter().map(|(_, w)| *w).collect::<Vec<_>>();
    assert!(why("Mod A").len() == 4 && why("Mod A").contains(&mods::Why::PcOnly) && why("Mod A").contains(&mods::Why::Format));
    assert_eq!(why("Mod B"), [mods::Why::Format]);
    let new = |n: &str| extras.files.iter().find(|f| f.0 == n).map(|f| match &f.1 { Content::Bytes(b) => b.clone(), _ => panic!() }).unwrap();
    assert_eq!(leaf(&new("G_COM/PLY/SON_TEX.AMB"), 0).1, two);
    assert_eq!(leaf(&new("G_COM/PLY/SON_TEX.AMB"), 1), leaf(&tex, 1));
    let bank = Table::read(&new("SOUND/SONICDL_SNG01.CSB")).unwrap();
    assert_eq!(bank.rows.len(), 6);

    // As the game reads it: the archive with the patch laid over it.
    let cache = dir.join("cache");
    let ready = sonic4_l10n::prepare_mods(&path, "en", &cache, Default::default(), &order).unwrap();
    let patch = std::fs::read(cache.join("en.s4lp")).unwrap();
    let u = |o: usize| u64::from_le_bytes(patch[o..o + 8].try_into().unwrap()) as usize;
    let mut whole = std::fs::read(&path).unwrap();
    whole.resize(u(64), 0);
    for i in 0..u(56) & 0xffff_ffff {
        let s = 80 + 24 * i;
        whole[u(s)..u(s) + u(s + 8)].copy_from_slice(&patch[u(s + 16)..u(s + 16) + u(s + 8)]);
    }
    let merged = dir.join("merged.cpk");
    std::fs::write(&merged, whole).unwrap();
    let mut m = Cpk::open(&merged).unwrap();
    assert_eq!(leaf(&get(&mut m, "G_COM/PLY/SON_TEX.AMB"), 0).1, two);
    let mut inner = Cpk::inside(&merged, &m, "SOUND/SONICDL_SNG01.CPK").unwrap();
    let t = Table::read(&get(&mut inner, title)).unwrap();
    assert_eq!(t.rows.len(), 2);
    assert_eq!(sound(&get(&mut inner, short)), emerald);
    for i in 0..songs.entries.len() {
        let n = songs.entries[i].path.clone();
        assert!(n == title || get(&mut inner, &n) == songs.read(i).unwrap(), "{n}");
    }
    assert!(ready.env.iter().any(|(k, _)| *k == "SONIC4_L10N_PATCH"));
    assert!(sonic4_l10n::prepare_mods(&path, "en", &cache, Default::default(), &order).unwrap().note.contains("up to date"));
    assert!(sonic4_l10n::prepare_mods(&path, "pt-BR", &cache, Default::default(), &order).unwrap().note.contains("overlay built"));
    // Without mods nothing is left of them.
    assert!(!sonic4_l10n::prepare(&path, "en", &cache).unwrap().env.iter().any(|(k, _)| *k == "SONIC4_L10N_PATCH"));
    std::fs::remove_dir_all(&dir).unwrap();
}

#[test]
fn a_picture_stands_for_the_texture_with_its_name() {
    let Some(path) = cpk() else { return };
    let dir = std::env::temp_dir().join(format!("s4-pictures-{}", std::process::id()));
    let (a, b, c) = (dir.join("A"), dir.join("B"), dir.join("C"));
    let mut game = Cpk::open(&path).unwrap();
    let i = game.find("G_COM/PLY/SON_TEX.AMB").unwrap();
    let tex = game.read(i).unwrap();
    let own = |b: &[u8]| { let l = &amb::walk(b).unwrap()[0]; b[l.start..l.start + l.len].to_vec() };
    let first = amb::walk(&tex).unwrap()[0].name.clone();
    let stem = first.rsplit_once('.').unwrap().0;
    let mut png = Vec::new();
    image::DynamicImage::new_rgba8(64, 64).write_to(&mut std::io::Cursor::new(&mut png), image::ImageFormat::Png).unwrap();
    let mut dds = own(&tex);
    *dds.last_mut().unwrap() ^= 1;
    for m in [&a, &b, &c] {
        put(m.join("mod.ini"), b"");
    }
    put(a.join("G_COM/PLY/SON_TEX.AMB").join(format!("{stem}.png")), &png);
    put(a.join("preview.png"), &png);
    put(b.join("G_COM/PLY/SON_TEX.AMB").join(&first), &dds);
    put(b.join("G_COM/PLY/SON_TEX.AMB").join(format!("{stem}.png")), &png);
    put(c.join("G_COM/PLY/WRONG.AMB").join(format!("{stem}.png")), &png);
    let made = |order: &[PathBuf]| {
        let (extras, report) = mods::build(&path, order).unwrap();
        assert!(report.skipped.is_empty(), "{}", report.text());
        extras.files.iter().find(|f| f.0 == "G_COM/PLY/SON_TEX.AMB").map(|f| match &f.1 { Content::Bytes(b) => own(b), _ => panic!() }).unwrap()
    };
    let picture = made(&[a.clone()]);
    assert!(picture.starts_with(b"DDS ") && picture != own(&tex));
    assert_eq!(made(&[b.clone()]), dds);
    assert_eq!(made(&[a.clone(), b.clone()]), picture);
    assert_eq!(made(&[b.clone(), a.clone()]), dds);
    assert!(sonic4_l10n::sdk::check(&a, Some(&path)).unwrap().is_empty());
    assert_eq!(sonic4_l10n::sdk::check(&c, Some(&path)).unwrap().len(), 1);
    std::fs::remove_dir_all(&dir).unwrap();
}

/// Looks and sounds leave the results comparable; levels and scripts do not.
#[test]
fn only_mods_that_change_the_play_say_so() {
    let Some(path) = cpk() else { return };
    let dir = std::env::temp_dir().join(format!("s4-plays-{}", std::process::id()));
    let looks = ["DDS", "CNO", "CNM", "CNV", "AMA", "AME", "TXB", "ADX", "AAX", "CSB", "VSH", "PSH"];
    let other = |n: &str| !looks.iter().any(|x| n.to_ascii_uppercase().ends_with(&format!(".{x}")));
    let mut game = Cpk::open(&path).unwrap();
    let levels: Vec<usize> = (0..game.entries.len()).filter(|&i| game.entries[i].path.starts_with("G_ZONE1/MAP") && game.entries[i].path.ends_with(".AMB")).collect();
    let (name, amb, at) = levels.into_iter().find_map(|i| {
        let b = game.read(i).unwrap();
        let at = amb::walk(&b).ok()?.iter().position(|l| other(&l.name) && l.len > 16)?;
        Some((game.entries[i].path.clone(), b, at))
    }).unwrap();
    let leaf = &amb::walk(&amb).unwrap()[at];
    let mut changed = amb.clone();
    changed[leaf.start + leaf.len - 1] ^= 1;
    let plays = |m: &std::path::Path| mods::build(&path, &[m.to_path_buf()]).unwrap().1.plays;
    let (same, whole, part) = (dir.join("Same"), dir.join("Whole"), dir.join("Part"));
    put(same.join("CONSOLE").join(&name), &amb);
    put(whole.join("CONSOLE").join(&name), &changed);
    put(part.join("CONSOLE").join(&name).join(leaf.name.replace('\\', "/")), &changed[leaf.start..leaf.start + leaf.len]);
    assert_eq!((plays(&same), plays(&whole), plays(&part)), (false, true, true), "{name} {}", leaf.name);
    let cache = dir.join("cache");
    let told = |m: &std::path::Path| {
        let ready = sonic4_l10n::prepare_mods(&path, "en", &cache, Default::default(), &[m.to_path_buf()]).unwrap();
        ready.env.iter().any(|(k, _)| *k == sonic4_l10n::MODS_PLAY)
    };
    let script = dir.join("Script");
    sonic4_l10n::sdk::create(&script, "Script", "").unwrap();
    // The second time from what the first one left.
    assert_eq!([told(&whole), told(&whole), told(&same), told(&script)], [true, true, false, true]);
    std::fs::remove_dir_all(&dir).unwrap();
}

/// Textures with light and shadow painted in: the model goes with them, unless another mod
/// changes the same character.
#[test]
fn painted_textures_and_a_mod() {
    let Some(path) = cpk() else { return };
    let dir = std::env::temp_dir().join(format!("s4-painted-{}", std::process::id()));
    let (phone, other) = (dir.join("phone"), dir.join("other"));
    let mut c = Cpk::open(&path).unwrap();
    let i = c.find("G_COM/PLY/SON_TEX.AMB").unwrap();
    let tex = c.read(i).unwrap();
    let leaves = amb::walk(&tex).unwrap();
    let leaf = |n: &str| leaves.iter().find(|l| l.name.eq_ignore_ascii_case(n)).map(|l| {
        let mut b = tex[l.start..l.start + l.len].to_vec();
        *b.last_mut().unwrap() ^= 1;
        b
    }).unwrap();
    let body = "CHR_SONIC_BODY01_DIF.DDS";
    put(phone.join(mods::PAINTED), b"");
    put(phone.join("G_COM/PLY/SON_TEX.AMB").join(body), &leaf(body));
    let changed = |folders: &[PathBuf]| mods::build(&path, folders).unwrap().0.files.into_iter().map(|f| f.0).collect::<Vec<_>>();
    let both = ["G_COM/PLY/SON_MDL.AMB", "G_COM/PLY/SON_TEX.AMB"];
    let mut files = changed(&[phone.clone()]);
    files.sort();
    assert_eq!(files, both);
    put(other.join("G_COM/PLY/SON_TEX.AMB/CHR_SONIC_SHOES_DIF.DDS"), &leaf("CHR_SONIC_SHOES_DIF.DDS"));
    assert_eq!(changed(&[other, phone]), both[1..]);
    std::fs::remove_dir_all(&dir).unwrap();
}

/// The first Sonic of the phone version goes in whole, before its textures and never with a
/// mod for Sonic. S4_CLASSIC=<the folder of an import>
#[test]
fn classic_sonic_and_others() {
    let (Some(path), Some(classic)) = (cpk(), std::env::var_os("S4_CLASSIC").map(PathBuf::from)) else { return };
    let dir = std::env::temp_dir().join(format!("s4-classic-{}", std::process::id()));
    let (phone, other) = (dir.join("phone"), dir.join("other"));
    let build = |folders: &[&PathBuf]| {
        let mut files: Vec<_> = mods::build(&path, &folders.iter().map(|p| p.to_path_buf()).collect::<Vec<_>>()).unwrap().0.files.into_iter().map(|f| f.0).collect();
        files.sort();
        files
    };
    let own = ["G_COM/PLY/SON_MDL.AMB", "G_COM/PLY/SON_MTN.AMB", "G_COM/PLY/SON_TEX.AMB", "G_COM/PLY/SSON_MDL.AMB", "G_COM/PLY/SSON_TEX.AMB"];
    assert_eq!(build(&[&classic]), own);
    assert!(!mods::build(&path, &[classic.clone()]).unwrap().1.plays, "only a look");
    let mut c = Cpk::open(&path).unwrap();
    let mut leaf = |archive: &str| {
        let b = c.read(c.find(archive).unwrap()).unwrap();
        let e = amb::walk(&b).unwrap().into_iter().find(|e| e.name.to_ascii_uppercase().ends_with(".DDS")).unwrap();
        let mut d = b[e.start..e.start + e.len].to_vec();
        *d.last_mut().unwrap() ^= 1;
        (format!("{archive}/{}", e.name), d)
    };
    let (name, data) = leaf("G_COM/PLY/SON_TEX.AMB");
    put(phone.join(mods::PAINTED), b"");
    put(phone.join(&name), &data);
    assert_eq!(build(&[&classic, &phone]), own);
    put(other.join(&name), &data);
    assert_eq!(build(&[&other, &classic, &phone]), own[2..3]);
    std::fs::remove_dir_all(&dir).unwrap();
}
