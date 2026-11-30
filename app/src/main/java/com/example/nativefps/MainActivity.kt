package com.example.nativefps

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.EditText
import android.widget.TextView
import kotlin.random.Random

/** Hosts the GL surface, the lobby UI and the touch controls. */
class MainActivity : Activity() {

    private lateinit var glView: GLSurfaceView
    private lateinit var lobbyPanel: View
    private lateinit var gameControls: View
    private lateinit var nicknameInput: EditText
    private lateinit var serverInput: EditText
    private lateinit var statusText: TextView
    private lateinit var btnConnect: Button
    private lateinit var btnMatch: Button
    private lateinit var btnDisconnect: Button
    private lateinit var btnOffline: Button
    private lateinit var hpText: TextView
    private lateinit var weaponText: TextView
    private lateinit var stateText: TextView

    private val uiHandler = Handler(Looper.getMainLooper())
    private val uiPoller = object : Runnable {
        override fun run() {
            refreshUi()
            uiHandler.postDelayed(this, UI_REFRESH_MS)
        }
    }

    private var lookPointer = -1
    private var lastLookX = 0f
    private var lastLookY = 0f

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        setContentView(R.layout.activity_main)

        NativeBridge.create(assets)

        bindViews()
        setupGlSurface()
        setupLobby()
        setupControls()
    }

    private fun bindViews() {
        glView = findViewById(R.id.glSurface)
        lobbyPanel = findViewById(R.id.lobbyPanel)
        gameControls = findViewById(R.id.gameControls)
        nicknameInput = findViewById(R.id.nicknameInput)
        serverInput = findViewById(R.id.serverInput)
        statusText = findViewById(R.id.statusText)
        btnConnect = findViewById(R.id.btnConnect)
        btnMatch = findViewById(R.id.btnMatch)
        btnDisconnect = findViewById(R.id.btnDisconnect)
        btnOffline = findViewById(R.id.btnOffline)
        hpText = findViewById(R.id.hpText)
        weaponText = findViewById(R.id.weaponText)
        stateText = findViewById(R.id.stateText)
    }

    private fun setupGlSurface() {
        glView.setEGLContextClientVersion(3)
        glView.setEGLConfigChooser(8, 8, 8, 8, 16, 0)
        glView.preserveEGLContextOnPause = false
        glView.setRenderer(GameRenderer())
        glView.renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
    }

    private fun setupLobby() {
        val prefs = getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        nicknameInput.setText(prefs.getString(KEY_NICK, "Player${Random.nextInt(100, 999)}"))
        serverInput.setText(prefs.getString(KEY_SERVER, DEFAULT_SERVER))

        btnConnect.setOnClickListener {
            val nickname = currentNickname()
            val server = serverInput.text.toString().trim().ifEmpty { DEFAULT_SERVER }
            prefs.edit().putString(KEY_NICK, nickname).putString(KEY_SERVER, server).apply()

            val host = server.substringBefore(':').ifEmpty { "10.0.2.2" }
            val port = server.substringAfter(':', "").toIntOrNull() ?: DEFAULT_PORT
            // Name resolution can be slow, so keep it off the UI thread.
            Thread { NativeBridge.connect(host, port, nickname) }.start()
        }

        btnMatch.setOnClickListener {
            if (NativeBridge.getNetState() == NativeBridge.NET_QUEUEING) {
                NativeBridge.cancelMatchmaking()
            } else {
                NativeBridge.startMatchmaking()
            }
        }

        btnDisconnect.setOnClickListener { Thread { NativeBridge.disconnect() }.start() }
        btnOffline.setOnClickListener { NativeBridge.startOffline(currentNickname()) }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupControls() {
        findViewById<JoystickView>(R.id.joystick).onMove = { x, y -> NativeBridge.setMove(x, y) }

        // Drag on the free area to aim; every finger delta becomes a camera rotation.
        findViewById<View>(R.id.lookArea).setOnTouchListener { _, e ->
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                    if (lookPointer == -1) {
                        val i = e.actionIndex
                        lookPointer = e.getPointerId(i)
                        lastLookX = e.getX(i)
                        lastLookY = e.getY(i)
                    }
                }
                MotionEvent.ACTION_MOVE -> {
                    val i = e.findPointerIndex(lookPointer)
                    if (i >= 0) {
                        NativeBridge.addLook(e.getX(i) - lastLookX, e.getY(i) - lastLookY)
                        lastLookX = e.getX(i)
                        lastLookY = e.getY(i)
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                    if (e.actionMasked == MotionEvent.ACTION_CANCEL ||
                        e.getPointerId(e.actionIndex) == lookPointer
                    ) {
                        lookPointer = -1
                    }
                }
            }
            true
        }

        findViewById<Button>(R.id.btnFire).setOnTouchListener { _, e ->
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> NativeBridge.setFire(true)
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> NativeBridge.setFire(false)
            }
            true
        }

        findViewById<Button>(R.id.btnReload).setOnClickListener { NativeBridge.reload() }
        findViewById<Button>(R.id.btnSwitch).setOnClickListener { NativeBridge.nextWeapon() }
        findViewById<Button>(R.id.btnExit).setOnClickListener { leaveGame() }

        val weaponButtons = intArrayOf(R.id.btnW0, R.id.btnW1, R.id.btnW2, R.id.btnW3)
        weaponButtons.forEachIndexed { index, id ->
            findViewById<Button>(id).setOnClickListener { NativeBridge.switchWeapon(index) }
        }
    }

    private fun currentNickname(): String =
        nicknameInput.text.toString().trim().ifEmpty { "Player" }.take(16)

    private fun leaveGame() {
        NativeBridge.setMove(0f, 0f)
        NativeBridge.setFire(false)
        Thread { NativeBridge.leaveMatch() }.start()
    }

    private fun refreshUi() {
        val mode = NativeBridge.getGameMode()
        val net = NativeBridge.getNetState()
        val inGame = mode != NativeBridge.MODE_MENU

        lobbyPanel.visibility = if (inGame) View.GONE else View.VISIBLE
        gameControls.visibility = if (inGame) View.VISIBLE else View.GONE

        if (!inGame) {
            statusText.text = NativeBridge.getStatusText()
            btnConnect.isEnabled = net == NativeBridge.NET_DISCONNECTED
            btnDisconnect.isEnabled = net != NativeBridge.NET_DISCONNECTED
            btnMatch.isEnabled = net == NativeBridge.NET_LOBBY || net == NativeBridge.NET_QUEUEING
            btnMatch.text = if (net == NativeBridge.NET_QUEUEING) "Cancel Search" else "Find Match"
            return
        }

        val hud = NativeBridge.getHud()
        hpText.text = "HP ${hud[0]}"
        weaponText.text = "${NativeBridge.getWeaponName(hud[3])}  ${hud[1]} / ${hud[2]}"
        stateText.text = when {
            hud[5] == 0 -> "YOU DIED - respawning..."
            hud[4] == 1 -> "RELOADING"
            else -> ""
        }
    }

    @Suppress("DEPRECATION")
    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            window.decorView.systemUiVisibility = (View.SYSTEM_UI_FLAG_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    or View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION)
        }
    }

    @Suppress("DEPRECATION", "OVERRIDE_DEPRECATION")
    override fun onBackPressed() {
        if (NativeBridge.getGameMode() != NativeBridge.MODE_MENU) {
            leaveGame()
        } else {
            super.onBackPressed()
        }
    }

    override fun onResume() {
        super.onResume()
        glView.onResume()
        NativeBridge.onResume()
        uiHandler.post(uiPoller)
    }

    override fun onPause() {
        uiHandler.removeCallbacks(uiPoller)
        NativeBridge.onPause()
        glView.onPause()
        super.onPause()
    }

    override fun onDestroy() {
        NativeBridge.destroy()
        super.onDestroy()
    }

    companion object {
        private const val PREFS = "nativefps"
        private const val KEY_NICK = "nickname"
        private const val KEY_SERVER = "server"
        private const val DEFAULT_PORT = 7777
        // 10.0.2.2 is the host machine as seen from the Android emulator.
        private const val DEFAULT_SERVER = "10.0.2.2:7777"
        private const val UI_REFRESH_MS = 150L
    }
}
