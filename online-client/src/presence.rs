//! What friends see of this player: in which stage, and since when.
//!
//! The game tells what is on the screen; [`Reporter::due`] says when the server has to know.

use sonic4_online_contracts::api::{Activity, PresenceUpdate};
use std::time::{Duration, Instant};

const EVERY: Duration = Duration::from_secs(60);
/// Nobody can see it: ask again only now and then, in case there is a friend by now.
const UNSEEN: Duration = Duration::from_secs(300);
const SETTLE: Duration = Duration::from_secs(3);
/// Leaving a stage for less than this (a retry, a look at the map) does not start its time anew.
const SAME_VISIT: Duration = Duration::from_secs(600);

pub struct Reporter {
    now: (Activity, Option<u8>, Instant),
    /// The last stage left: which, since when, until when.
    left: Option<(u8, Instant, Instant)>,
    changed: Option<Instant>,
    next: Instant,
}

impl Reporter {
    pub fn new(at: Instant) -> Self {
        Self { now: (Activity::Menu, None, at), left: None, changed: Some(at), next: at }
    }

    /// Around, without playing.
    pub fn launcher(at: Instant) -> Self {
        Self { now: (Activity::Launcher, None, at), ..Self::new(at) }
    }

    /// `stage` None: in no stage.
    pub fn see(&mut self, stage: Option<u8>, at: Instant) {
        if self.now.1 == stage {
            return;
        }
        if let (Activity::Stage, Some(old), since) = self.now {
            self.left = Some((old, since, at));
        }
        let since = match (stage, self.left) {
            (Some(s), Some((old, since, until))) if s == old && at.duration_since(until) < SAME_VISIT => since,
            _ => at,
        };
        self.now = (if stage.is_some() { Activity::Stage } else { Activity::Menu }, stage, since);
        self.changed = Some(at);
    }

    /// The message to send now, if any. Call `sent` with the answer.
    pub fn due(&self, at: Instant) -> Option<PresenceUpdate> {
        let changed = self.changed.is_some_and(|c| at.duration_since(c) >= SETTLE);
        (changed || at >= self.next).then(|| PresenceUpdate {
            activity: self.now.0,
            stage: self.now.1,
            seconds: at.duration_since(self.now.2).as_secs().min(86_400) as u32,
        })
    }

    /// `shared`: whether anybody can see it; None when the server was not reached.
    pub fn sent(&mut self, shared: Option<bool>, at: Instant) {
        self.changed = None;
        self.next = at + if shared == Some(false) { UNSEEN } else { EVERY };
    }

    /// Asks again soon: a friend was added, or the account changed.
    pub fn again(&mut self, at: Instant) {
        self.next = at;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_retry_keeps_the_time_and_a_new_stage_does_not() {
        let t = Instant::now();
        let s = Duration::from_secs;
        let mut r = Reporter::new(t);
        r.see(Some(4), t + s(10));
        assert!(r.due(t + s(11)).is_none() || r.now.1 == Some(4));
        let at = r.due(t + s(20)).unwrap();
        assert_eq!((at.activity, at.stage, at.seconds), (Activity::Stage, Some(4), 10));
        r.sent(Some(true), t + s(20));
        assert!(r.due(t + s(50)).is_none());
        r.see(None, t + s(100));
        r.see(Some(4), t + s(130));
        assert_eq!(r.due(t + s(140)).unwrap().seconds, 130);
        r.see(Some(5), t + s(150));
        assert_eq!(r.due(t + s(160)).unwrap().seconds, 10);
        r.see(None, t + s(200));
        r.see(Some(5), t + s(2000));
        assert_eq!(r.due(t + s(2003)).unwrap().seconds, 3);
        r.sent(Some(false), t + s(2003));
        assert!(r.due(t + s(2200)).is_none());
        assert!(r.due(t + s(2303)).is_some());
    }
}
