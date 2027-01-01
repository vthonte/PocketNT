// Minimal JNI bridge for receiving AHardwareBuffer handles over an abstract
// AF_UNIX SOCK_SEQPACKET socket and exposing them as android.hardware.HardwareBuffer.
#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#include <android/hardware_buffer_jni.h>
#include <jni.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>

extern "C" {

JNIEXPORT jint JNICALL Java_com_pocketnt_app_DirectFrame_nativeConnect(
        JNIEnv* env, jclass, jstring jname, jlong view_hwnd) {
    if (!jname) return -1;
    const char* raw = env->GetStringUTFChars(jname, nullptr);
    if (!raw) return -1;
    const size_t len = std::strlen(raw);
    int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        env->ReleaseStringUTFChars(jname, raw);
        return -1;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const size_t copy = std::min(len, sizeof(addr.sun_path) - 2);
    std::memcpy(addr.sun_path + 1, raw, copy);
    env->ReleaseStringUTFChars(jname, raw);
    const socklen_t alen = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + copy);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), alen) != 0) {
        ::close(fd);
        return -1;
    }
    const uint64_t hwnd = static_cast<uint64_t>(view_hwnd);
    ssize_t sent;
    do sent = ::send(fd, &hwnd, sizeof hwnd, MSG_NOSIGNAL);
    while (sent < 0 && errno == EINTR);
    if (sent != static_cast<ssize_t>(sizeof hwnd)) {
        ::close(fd);
        return -1;
    }
    return fd;
}

JNIEXPORT jobject JNICALL Java_com_pocketnt_app_DirectFrame_nativeRecv(
        JNIEnv* env, jclass, jint sock_fd) {
    if (sock_fd < 0) return nullptr;
    AHardwareBuffer* ahb = nullptr;
    if (AHardwareBuffer_recvHandleFromUnixSocket(sock_fd, &ahb) != 0 || !ahb) return nullptr;
    jobject obj = AHardwareBuffer_toHardwareBuffer(env, ahb);
    AHardwareBuffer_release(ahb);
    return obj;
}

JNIEXPORT void JNICALL Java_com_pocketnt_app_DirectFrame_nativeClose(
        JNIEnv*, jclass, jint sock_fd) {
    if (sock_fd >= 0) ::close(sock_fd);
}

}  // extern "C"
#endif  // __ANDROID__
