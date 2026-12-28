//! Background calls for an interface that must never wait.

use crate::http::Error;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{channel, Receiver, TryRecvError};
use std::sync::Arc;

/// Tells a running call to stop: no further attempt is made and its result is discarded.
#[derive(Clone, Default)]
pub struct Cancel(Arc<AtomicBool>);

impl Cancel {
    pub fn cancel(&self) {
        self.0.store(true, Ordering::Relaxed);
    }
    pub fn is_cancelled(&self) -> bool {
        self.0.load(Ordering::Relaxed)
    }
}

/// One call in progress. Dropping it cancels the call.
pub struct Task<T> {
    result: Receiver<Result<T, Error>>,
    cancel: Cancel,
}

impl<T: Send + 'static> Task<T> {
    /// `wake` runs once the result can be read, for example to request a repaint.
    pub fn spawn(
        wake: impl FnOnce() + Send + 'static,
        work: impl FnOnce(&Cancel) -> Result<T, Error> + Send + 'static,
    ) -> Self {
        let (sender, result) = channel();
        let cancel = Cancel::default();
        let theirs = cancel.clone();
        let spawned = std::thread::Builder::new().name("online".into()).spawn(move || {
            let value = work(&theirs);
            if !theirs.is_cancelled() && sender.send(value).is_ok() {
                wake();
            }
        });
        // If the system refuses a thread the sender is gone and `poll` reports it.
        drop(spawned);
        Self { result, cancel }
    }

    /// The result, once. None while the call is running.
    pub fn poll(&self) -> Option<Result<T, Error>> {
        match self.result.try_recv() {
            Ok(value) => Some(value),
            Err(TryRecvError::Empty) => None,
            Err(TryRecvError::Disconnected) => Some(Err(Error::Local("the background task stopped".into()))),
        }
    }
}

impl<T> Drop for Task<T> {
    fn drop(&mut self) {
        self.cancel.cancel();
    }
}
