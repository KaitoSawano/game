package com.example.nativefps

import android.content.res.AssetManager

/** Thin JNI facade over the C++ engine (see native-lib.cpp). */
object NativeBridge {
    init {
        System.loadLibrary("nativefps")
    }

    // Game modes reported by getGameMode().
    const val MODE_MENU = 0
    const val MODE_OFFLINE = 1
    const val MODE_ONLINE = 2

    // Network states reported by getNetState().
    const val NET_DISCONNECTED = 0
    const val NET_CONNECTING = 1
    const val NET_LOBBY = 2
    const val NET_QUEUEING = 3
    const val NET_MATCH_FOUND = 4

    @JvmStatic external fun create(assetManager: AssetManager)
    @JvmStatic external fun destroy()

    @JvmStatic external fun onSurfaceCreated()
    @JvmStatic external fun onSurfaceChanged(width: Int, height: Int)
    @JvmStatic external fun onDrawFrame()
    @JvmStatic external fun onPause()
    @JvmStatic external fun onResume()

    @JvmStatic external fun setMove(x: Float, y: Float)
    @JvmStatic external fun addLook(dx: Float, dy: Float)
    @JvmStatic external fun setFire(held: Boolean)
    @JvmStatic external fun reload()
    @JvmStatic external fun switchWeapon(weaponId: Int)
    @JvmStatic external fun nextWeapon()

    @JvmStatic external fun connect(host: String, port: Int, nickname: String): Boolean
    @JvmStatic external fun startMatchmaking(): Boolean
    @JvmStatic external fun cancelMatchmaking(): Boolean
    @JvmStatic external fun disconnect()
    @JvmStatic external fun startOffline(nickname: String)
    @JvmStatic external fun leaveMatch()

    @JvmStatic external fun getNetState(): Int
    @JvmStatic external fun getGameMode(): Int
    @JvmStatic external fun getStatusText(): String

    /** Returns [hp, ammoInMag, ammoReserve, weaponId, reloading, alive, mode]. */
    @JvmStatic external fun getHud(): IntArray
    @JvmStatic external fun getWeaponName(weaponId: Int): String
}
