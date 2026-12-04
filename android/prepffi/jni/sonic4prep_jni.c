/* JNI bridge for com.sonic4recomp.PrepNative -> sonic4-prep-ffi. */
#include <jni.h>
#include <stdlib.h>
#include <string.h>

typedef void (*s4p_progress_fn)(void* user, const char* stage, float fraction, const char* detail);
int s4p_prepare(int zip_fd, int pkg_fd, int rap_fd, const char* keys_path, const char* out_dir,
                s4p_progress_fn cb, void* user, char* msg, size_t msg_len);
int s4p_check_keys(const char* keys_path, char* msg, size_t msg_len);
void s4p_cancel(void);
const char* s4p_version(void);

#define MSG_CAP 8192

typedef struct {
    JNIEnv* env;
    jobject listener;
    jmethodID on_progress;
} Progress;

static void on_progress(void* user, const char* stage, float fraction, const char* detail)
{
    Progress* p = (Progress*)user;
    if (!p->listener || !p->on_progress) return;
    jstring js = (*p->env)->NewStringUTF(p->env, stage);
    jstring jd = (*p->env)->NewStringUTF(p->env, detail);
    (*p->env)->CallVoidMethod(p->env, p->listener, p->on_progress, js, (jfloat)fraction, jd);
    if ((*p->env)->ExceptionCheck(p->env)) (*p->env)->ExceptionClear(p->env);
    (*p->env)->DeleteLocalRef(p->env, js);
    (*p->env)->DeleteLocalRef(p->env, jd);
}

/* Returns "OK:<json>" or "ERR:<code>: <message>". */
JNIEXPORT jstring JNICALL
Java_com_sonic4recomp_PrepNative_prepare(JNIEnv* env, jclass cls, jint zip_fd, jint pkg_fd,
                                                  jint rap_fd, jstring keys, jstring out, jobject listener)
{
    (void)cls;
    const char* k = keys ? (*env)->GetStringUTFChars(env, keys, NULL) : NULL;
    const char* o = out ? (*env)->GetStringUTFChars(env, out, NULL) : NULL;
    Progress p = { env, listener, NULL };
    if (listener) {
        jclass lc = (*env)->GetObjectClass(env, listener);
        p.on_progress = (*env)->GetMethodID(env, lc, "onProgress", "(Ljava/lang/String;FLjava/lang/String;)V");
        (*env)->DeleteLocalRef(env, lc);
    }
    char* msg = (char*)calloc(1, MSG_CAP + 4);
    if (!msg) return NULL;
    memcpy(msg, "OK:", 3);
    int rc = s4p_prepare(zip_fd, pkg_fd, rap_fd, k, o, on_progress, &p, msg + 3, MSG_CAP);
    if (rc != 0) {
        memmove(msg + 4, msg + 3, strlen(msg + 3) + 1);
        memcpy(msg, "ERR:", 4);
    }
    if (k) (*env)->ReleaseStringUTFChars(env, keys, k);
    if (o) (*env)->ReleaseStringUTFChars(env, out, o);
    jstring result = (*env)->NewStringUTF(env, msg);
    free(msg);
    return result;
}

JNIEXPORT jstring JNICALL
Java_com_sonic4recomp_PrepNative_checkKeys(JNIEnv* env, jclass cls, jstring keys)
{
    (void)cls;
    const char* k = keys ? (*env)->GetStringUTFChars(env, keys, NULL) : NULL;
    char msg[1024 + 4];
    memcpy(msg, "OK:", 3);
    int rc = s4p_check_keys(k, msg + 3, 1024);
    if (rc != 0) {
        memmove(msg + 4, msg + 3, strlen(msg + 3) + 1);
        memcpy(msg, "ERR:", 4);
    }
    if (k) (*env)->ReleaseStringUTFChars(env, keys, k);
    return (*env)->NewStringUTF(env, msg);
}

JNIEXPORT void JNICALL
Java_com_sonic4recomp_PrepNative_cancel(JNIEnv* env, jclass cls)
{
    (void)env; (void)cls;
    s4p_cancel();
}

JNIEXPORT jstring JNICALL
Java_com_sonic4recomp_PrepNative_version(JNIEnv* env, jclass cls)
{
    (void)cls;
    return (*env)->NewStringUTF(env, s4p_version());
}
