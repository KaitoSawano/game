#include <android/asset_manager_jni.h>
#include <jni.h>

#include <memory>
#include <mutex>
#include <string>

#include "GameEngine.h"
#include "Log.h"
#include "Weapon.h"

// JNI bridge between com.example.nativefps.NativeBridge and the C++ engine.

namespace {

std::mutex g_mutex;
std::shared_ptr<GameEngine> g_engine;
jobject g_assetManagerRef = nullptr;  // Global ref keeps the AAssetManager valid.

std::shared_ptr<GameEngine> engine() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_engine;
}

std::string toStdString(JNIEnv* env, jstring value) {
  if (value == nullptr) return std::string();
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (chars == nullptr) return std::string();
  std::string result(chars);
  env->ReleaseStringUTFChars(value, chars);
  return result;
}

}  // namespace

extern "C" {

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_create(JNIEnv* env, jclass,
                                                                      jobject assetManager) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_engine.reset();
  if (g_assetManagerRef != nullptr) env->DeleteGlobalRef(g_assetManagerRef);
  g_assetManagerRef = env->NewGlobalRef(assetManager);

  g_engine = std::make_shared<GameEngine>();
  AAssetManager* manager = AAssetManager_fromJava(env, g_assetManagerRef);
  if (!g_engine->initAudio(manager)) LOGW("Audio initialisation reported a problem");
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_destroy(JNIEnv* env, jclass) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_engine.reset();
  if (g_assetManagerRef != nullptr) {
    env->DeleteGlobalRef(g_assetManagerRef);
    g_assetManagerRef = nullptr;
  }
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_onSurfaceCreated(JNIEnv*, jclass) {
  if (auto e = engine()) e->onSurfaceCreated();
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_onSurfaceChanged(JNIEnv*, jclass,
                                                                                jint width,
                                                                                jint height) {
  if (auto e = engine()) e->onSurfaceChanged(width, height);
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_onDrawFrame(JNIEnv*, jclass) {
  if (auto e = engine()) e->onDrawFrame();
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_onPause(JNIEnv*, jclass) {
  if (auto e = engine()) e->onPause();
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_onResume(JNIEnv*, jclass) {
  if (auto e = engine()) e->onResume();
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_setMove(JNIEnv*, jclass, jfloat x,
                                                                       jfloat y) {
  if (auto e = engine()) e->setMoveInput(x, y);
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_addLook(JNIEnv*, jclass, jfloat dx,
                                                                       jfloat dy) {
  if (auto e = engine()) e->addLookInput(dx, dy);
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_setFire(JNIEnv*, jclass,
                                                                       jboolean held) {
  if (auto e = engine()) e->setFireHeld(held == JNI_TRUE);
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_reload(JNIEnv*, jclass) {
  if (auto e = engine()) e->requestReload();
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_switchWeapon(JNIEnv*, jclass,
                                                                            jint weaponId) {
  if (auto e = engine()) e->requestSwitchWeapon(weaponId);
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_nextWeapon(JNIEnv*, jclass) {
  if (auto e = engine()) e->requestNextWeapon();
}

JNIEXPORT jboolean JNICALL Java_com_example_nativefps_NativeBridge_connect(JNIEnv* env, jclass,
                                                                           jstring host, jint port,
                                                                           jstring nickname) {
  auto e = engine();
  if (!e) return JNI_FALSE;
  return e->connectToLobby(toStdString(env, host), port, toStdString(env, nickname)) ? JNI_TRUE
                                                                                      : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_example_nativefps_NativeBridge_startMatchmaking(JNIEnv*,
                                                                                    jclass) {
  auto e = engine();
  return (e && e->startMatchmaking()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_example_nativefps_NativeBridge_cancelMatchmaking(JNIEnv*,
                                                                                     jclass) {
  auto e = engine();
  return (e && e->cancelMatchmaking()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_disconnect(JNIEnv*, jclass) {
  if (auto e = engine()) e->disconnectFromLobby();
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_startOffline(JNIEnv* env, jclass,
                                                                            jstring nickname) {
  if (auto e = engine()) e->startOffline(toStdString(env, nickname));
}

JNIEXPORT void JNICALL Java_com_example_nativefps_NativeBridge_leaveMatch(JNIEnv*, jclass) {
  if (auto e = engine()) e->leaveMatch();
}

JNIEXPORT jint JNICALL Java_com_example_nativefps_NativeBridge_getNetState(JNIEnv*, jclass) {
  auto e = engine();
  return e ? static_cast<jint>(e->netState()) : 0;
}

JNIEXPORT jint JNICALL Java_com_example_nativefps_NativeBridge_getGameMode(JNIEnv*, jclass) {
  auto e = engine();
  return e ? static_cast<jint>(e->mode()) : 0;
}

JNIEXPORT jstring JNICALL Java_com_example_nativefps_NativeBridge_getStatusText(JNIEnv* env,
                                                                                jclass) {
  auto e = engine();
  return env->NewStringUTF(e ? e->statusText().c_str() : "Engine not ready");
}

// Returns [hp, ammoInMag, ammoReserve, weaponId, reloading(0/1), alive(0/1), mode].
JNIEXPORT jintArray JNICALL Java_com_example_nativefps_NativeBridge_getHud(JNIEnv* env, jclass) {
  GameEngine::HudInfo hud;
  if (auto e = engine()) hud = e->hud();
  const jint values[7] = {hud.hp,
                          hud.ammoInMag,
                          hud.ammoReserve,
                          hud.weaponId,
                          hud.reloading ? 1 : 0,
                          hud.alive ? 1 : 0,
                          hud.mode};
  jintArray result = env->NewIntArray(7);
  if (result != nullptr) env->SetIntArrayRegion(result, 0, 7, values);
  return result;
}

JNIEXPORT jstring JNICALL Java_com_example_nativefps_NativeBridge_getWeaponName(JNIEnv* env, jclass,
                                                                                jint weaponId) {
  return env->NewStringUTF(getWeaponDef(static_cast<int>(weaponId)).name);
}

}  // extern "C"
