package com.sonic4recomp;

/** JNI entry points of libsonic4prep.so (android/prepffi). */
final class PrepNative {
    static {
        System.loadLibrary("sonic4prep");
    }

    interface Listener {
        void onProgress(String stage, float fraction, String detail);
    }

    private PrepNative() {}

    /**
     * Pass zipFd >= 0 for a ZIP holding the PKG and RAP, or pkgFd and rapFd.
     * Returns "OK:&lt;install json&gt;" or "ERR:&lt;code&gt;: &lt;message&gt;".
     */
    static native String prepare(int zipFd, int pkgFd, int rapFd, String keysPath, String outDir, Listener listener);

    /** Returns "OK:..." when the keys file has every section the import needs. */
    static native String checkKeys(String keysPath);

    static native void cancel();

    static native String version();
}
