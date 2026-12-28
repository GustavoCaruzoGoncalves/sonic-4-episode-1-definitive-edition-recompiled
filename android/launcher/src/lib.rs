//! Entry point Android's NativeActivity glue looks for. Everything else is the launcher
//! library shared with Windows and Linux.
#![cfg(target_os = "android")]

// Keeps the bridge linked; its exported functions are what the game asks for.
use sonic4_online as _;
use winit::platform::android::activity::AndroidApp;

#[no_mangle]
fn android_main(app: AndroidApp) {
    sonic4_launcher::run_android(app);
}
