package app.ge100fxlab

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.Switch
import android.widget.TextView
import android.widget.Toast

class MainActivity : Activity() {
    private lateinit var audioManager: AudioManager
    private lateinit var statusText: TextView
    private lateinit var inputText: TextView
    private lateinit var outputText: TextView
    private lateinit var connectButton: Button
    private var selectedInput: AudioDeviceInfo? = null
    private var selectedOutput: AudioDeviceInfo? = null
    private var isRunning = false

    private external fun nativeStart(inputDeviceId: Int, outputDeviceId: Int): Int
    private external fun nativeStop()
    private external fun nativeSetEffectEnabled(effect: Int, enabled: Boolean)
    private external fun nativeSetEffectParameter(effect: Int, value: Float)
    private external fun nativeSetMasterVolume(value: Float)
    private external fun nativeGetLastError(): String

    companion object {
        private const val REQUEST_AUDIO = 4101
        private val BG = Color.rgb(8, 11, 16)
        private val PANEL = Color.rgb(18, 24, 33)
        private val GREEN = Color.rgb(99, 230, 190)
        private val WHITE = Color.rgb(238, 243, 249)
        private val MUTED = Color.rgb(145, 157, 174)
        private val RED = Color.rgb(255, 112, 112)

        init {
            System.loadLibrary("ge100fx")
        }
    }

    private val deviceCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
            refreshDevices()
        }

        override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
            if (isRunning) stopAudio("Dispositivo USB desconectado")
            refreshDevices()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = BG
        window.navigationBarColor = BG
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        audioManager = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        setContentView(buildScreen())
        audioManager.registerAudioDeviceCallback(deviceCallback, null)
        refreshDevices()
    }

    override fun onResume() {
        super.onResume()
        if (::audioManager.isInitialized) refreshDevices()
    }

    override fun onDestroy() {
        if (::audioManager.isInitialized) audioManager.unregisterAudioDeviceCallback(deviceCallback)
        if (isRunning) nativeStop()
        isRunning = false
        super.onDestroy()
    }

    private fun buildScreen(): View {
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(BG)
        }
        val scroll = ScrollView(this).apply { isFillViewport = true }
        val content = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20), dp(22), dp(20), dp(30))
        }
        scroll.addView(content)
        root.addView(scroll, LinearLayout.LayoutParams(-1, 0, 1f))

        content.addView(label("GE100 FX LAB", 12, GREEN, true))
        content.addView(space(8))
        content.addView(label("EXPANDA O SOM\nDA SUA PEDALEIRA", 28, WHITE, true))
        content.addView(space(8))
        content.addView(label("Processador de efeitos complementar para Android", 13, MUTED, false))
        content.addView(space(22))

        val usb = panel()
        val usbHeader = row()
        usbHeader.addView(label("USB AUDIO LINK", 12, GREEN, true), LinearLayout.LayoutParams(0, -2, 1f))
        statusText = label("PROCURANDO USB…", 10, MUTED, true)
        usbHeader.addView(statusText)
        usb.addView(usbHeader)
        usb.addView(space(14))
        inputText = label("ENTRADA  •  aguardando USB", 13, WHITE, false)
        outputText = label("SAÍDA  •  aguardando USB", 13, WHITE, false)
        usb.addView(inputText)
        usb.addView(space(8))
        usb.addView(outputText)
        usb.addView(space(16))

        val actions = row()
        val refresh = button("ATUALIZAR", false) { refreshDevices() }
        connectButton = button("INICIAR ÁUDIO", true) { onConnectPressed() }
        actions.addView(refresh, LinearLayout.LayoutParams(0, dp(48), 1f).apply { marginEnd = dp(8) })
        actions.addView(connectButton, LinearLayout.LayoutParams(0, dp(48), 1f))
        usb.addView(actions)
        content.addView(usb)
        content.addView(space(16))

        val signal = panel()
        signal.addView(label("ROTEAMENTO", 12, GREEN, true))
        signal.addView(space(8))
        signal.addView(label("Guitarra  →  GE100 Pro  →  USB  →  efeitos do app  →  USB  →  saídas L/R e PHONES", 13, WHITE, false))
        signal.addView(space(8))
        signal.addView(label("Os efeitos originais da Mooer continuam ativos no seu preset. O aplicativo acrescenta uma nova camada de processamento.", 12, MUTED, false))
        content.addView(signal)
        content.addView(space(22))

        content.addView(label("PEDALBOARD", 12, GREEN, true))
        content.addView(space(5))
        content.addView(label("Escolha seus efeitos", 20, WHITE, true))
        content.addView(space(12))
        addEffectCard(content, "01  /  ANALOG DELAY", "Repetições com controle de mix", 0, true, 0.30f)
        content.addView(space(10))
        addEffectCard(content, "02  /  STUDIO REVERB", "Ambiência estéreo", 1, false, 0.24f)
        content.addView(space(10))
        addEffectCard(content, "03  /  CHORUS", "Largura e movimento", 2, false, 0.32f)
        content.addView(space(18))

        val master = panel()
        val masterRow = row()
        masterRow.addView(label("MASTER OUTPUT", 12, GREEN, true), LinearLayout.LayoutParams(0, -2, 1f))
        val masterValue = label("75%", 12, WHITE, true)
        masterRow.addView(masterValue)
        master.addView(masterRow)
        val masterSeek = SeekBar(this).apply {
            max = 100
            progress = 75
            progressTintList = ColorStateList.valueOf(GREEN)
            thumbTintList = ColorStateList.valueOf(GREEN)
            setOnSeekBarChangeListener(seekListener { value ->
                masterValue.text = (value * 100).toInt().toString() + "%"
                nativeSetMasterVolume(value)
            })
        }
        master.addView(masterSeek)
        content.addView(master)
        content.addView(space(18))
        content.addView(label("Conecte a porta USB de áudio da GE100 Pro. A conexão precisa ser USB de dados com suporte OTG.", 11, MUTED, false))
        content.addView(space(10))
        content.addView(label("VERSÃO 0.1.0  •  PROTÓTIPO", 10, MUTED, true))
        return root
    }

    private fun addEffectCard(
        parent: LinearLayout,
        title: String,
        subtitle: String,
        id: Int,
        initialEnabled: Boolean,
        initialValue: Float
    ) {
        val card = panel()
        val top = row()
        val names = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        names.addView(label(title, 13, WHITE, true))
        names.addView(space(3))
        names.addView(label(subtitle, 11, MUTED, false))
        top.addView(names, LinearLayout.LayoutParams(0, -2, 1f))

        val toggle = Switch(this).apply {
            isChecked = initialEnabled
            text = if (initialEnabled) "ON" else "OFF"
            textSize = 10f
            setTextColor(MUTED)
            buttonTintList = ColorStateList.valueOf(GREEN)
            setOnCheckedChangeListener { _, checked ->
                text = if (checked) "ON" else "OFF"
                nativeSetEffectEnabled(id, checked)
            }
        }
        top.addView(toggle)
        card.addView(top)
        card.addView(space(9))

        val valueRow = row()
        valueRow.addView(label("MIX / INTENSIDADE", 10, MUTED, true), LinearLayout.LayoutParams(0, -2, 1f))
        val valueText = label((initialValue * 100).toInt().toString() + "%", 11, WHITE, true)
        valueRow.addView(valueText)
        card.addView(valueRow)

        val seek = SeekBar(this).apply {
            max = 100
            progress = (initialValue * 100).toInt()
            progressTintList = ColorStateList.valueOf(GREEN)
            thumbTintList = ColorStateList.valueOf(GREEN)
            setOnSeekBarChangeListener(seekListener { value ->
                valueText.text = (value * 100).toInt().toString() + "%"
                nativeSetEffectParameter(id, value)
            })
        }
        card.addView(seek)
        nativeSetEffectEnabled(id, initialEnabled)
        nativeSetEffectParameter(id, initialValue)
        parent.addView(card)
    }

    private fun onConnectPressed() {
        if (isRunning) {
            stopAudio("Áudio parado")
            return
        }
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), REQUEST_AUDIO)
            return
        }
        startAudio()
    }

    private fun startAudio() {
        refreshDevices()
        val input = selectedInput
        val output = selectedOutput
        if (input == null || output == null) {
            Toast.makeText(this, "Conecte a GE100 Pro pela USB OTG e atualize a lista.", Toast.LENGTH_LONG).show()
            return
        }

        val result = nativeStart(input.id, output.id)
        if (result == 0) {
            isRunning = true
            connectButton.text = "PARAR ÁUDIO"
            connectButton.isEnabled = true
            statusText.text = "PROCESSANDO ÁUDIO"
            statusText.setTextColor(GREEN)
            Toast.makeText(this, "Áudio USB iniciado", Toast.LENGTH_SHORT).show()
        } else {
            val detail = nativeGetLastError()
            statusText.text = "FALHA NA CONEXÃO"
            statusText.setTextColor(RED)
            Toast.makeText(this, "Não foi possível abrir o áudio: " + detail, Toast.LENGTH_LONG).show()
        }
    }

    private fun stopAudio(message: String) {
        nativeStop()
        isRunning = false
        connectButton.text = "INICIAR ÁUDIO"
        refreshDevices()
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
    }

    private fun refreshDevices() {
        if (!::audioManager.isInitialized) return
        val devices = audioManager.getDevices(AudioManager.GET_DEVICES_ALL).toList()
        selectedInput = devices.firstOrNull { it.isSource && isUsbAudio(it) }
        selectedOutput = devices.firstOrNull { !it.isSource && isUsbAudio(it) }

        inputText.text = selectedInput?.let { "ENTRADA  •  " + it.productName + "  (ID " + it.id + ")" }
            ?: "ENTRADA  •  USB não detectado"
        outputText.text = selectedOutput?.let { "SAÍDA  •  " + it.productName + "  (ID " + it.id + ")" }
            ?: "SAÍDA  •  USB não detectado"

        val ready = selectedInput != null && selectedOutput != null
        statusText.text = if (isRunning) "PROCESSANDO" else if (ready) "USB DETECTADO" else "AGUARDANDO USB"
        statusText.setTextColor(if (ready || isRunning) GREEN else MUTED)
        connectButton.isEnabled = ready || isRunning
    }

    private fun isUsbAudio(device: AudioDeviceInfo): Boolean =
        device.type == AudioDeviceInfo.TYPE_USB_DEVICE || device.type == AudioDeviceInfo.TYPE_USB_HEADSET

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == REQUEST_AUDIO) {
            if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED) startAudio()
            else Toast.makeText(this, "A permissão de áudio é necessária para processar a guitarra.", Toast.LENGTH_LONG).show()
        }
    }

    private fun panel(): LinearLayout = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        setPadding(dp(16), dp(15), dp(16), dp(13))
        background = rounded(PANEL, dp(18), Color.rgb(35, 46, 60))
        elevation = dp(2).toFloat()
    }

    private fun row(): LinearLayout = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
    }

    private fun label(value: String, size: Int, color: Int, bold: Boolean): TextView =
        TextView(this).apply {
            text = value
            textSize = size.toFloat()
            setTextColor(color)
            typeface = if (bold) Typeface.DEFAULT_BOLD else Typeface.DEFAULT
            letterSpacing = if (bold && size <= 13) 0.04f else 0f
        }

    private fun button(value: String, primary: Boolean, action: () -> Unit): Button =
        Button(this).apply {
            text = value
            textSize = 11f
            isAllCaps = false
            setTextColor(if (primary) BG else WHITE)
            background = rounded(if (primary) GREEN else Color.rgb(35, 45, 58), dp(13), if (primary) GREEN else Color.rgb(35, 45, 58))
            setOnClickListener { action() }
        }

    private fun seekListener(change: (Float) -> Unit) = object : SeekBar.OnSeekBarChangeListener {
        override fun onProgressChanged(seekBar: SeekBar?, progress: Int, fromUser: Boolean) {
            change(progress / 100f)
        }
        override fun onStartTrackingTouch(seekBar: SeekBar?) = Unit
        override fun onStopTrackingTouch(seekBar: SeekBar?) = Unit
    }

    private fun space(height: Int): View = View(this).apply {
        layoutParams = LinearLayout.LayoutParams(1, dp(height))
    }

    private fun rounded(fill: Int, radius: Int, stroke: Int): GradientDrawable = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = radius.toFloat()
        setStroke(dp(1), stroke)
    }

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density).toInt()
}
