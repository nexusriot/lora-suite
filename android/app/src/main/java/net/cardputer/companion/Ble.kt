package net.cardputer.companion

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.json.JSONObject
import java.util.UUID

enum class ConnState { Idle, Scanning, Connecting, Connected }

data class ScanItem(val name: String, val address: String)
data class Msg(val from: String, val text: String, val rssi: Int, val mine: Boolean)
data class NodeInfo(val addr: String, val name: String, val batt: Int, val rssi: Int, val age: Long)
data class MeshInfo(
    val id: String, val name: String, val short: String = "",
    val lat: Double = 0.0, val lon: Double = 0.0, val hasPos: Boolean = false,
    val batt: Int = 0, val voltCv: Int = 0, val role: String = "", val hw: String = "",
    val rssi: Int = 0, val src: String = "", val age: Long = 0
) {
    val scanned get() = src == "scan"
    val volts get() = voltCv / 100.0
}

// Text heard on the Meshtastic channel. Only arrives while MeshScan or MeshChat
// owns the radio on the device — one radio can't watch both networks.
data class MeshMsg(val from: String, val text: String, val rssi: Int, val mine: Boolean)

// The Meshtastic network the device is configured for, plus what it derives to.
// Mirrors ctx.meshCfg / the MeshCfg screen.
data class MeshCfg(
    val region: Int = 0, val preset: Int = 0, val chan: String = "", val psk: String = "AQ==",
    val longName: String = "", val shortName: String = "", val role: Int = 1, val annc: Int = 0,
    val freq: Long = 0, val sf: Int = 0, val bw: Int = 0, val cr: Int = 0, val pwr: Int = 0,
    val hash: Int = 0, val slot: Int = 0, val slots: Int = 0, val fits: Boolean = true,
    val id: String = "",
    val effName: String = "", val effLong: String = "", val effShort: String = ""
) {
    val freqMhz get() = freq / 1e6
}

// Region/preset/role labels come from the firmware's own tables rather than a copy
// in the app, so adding a preset on the device does not need an app release.
data class MeshOpts(
    val regions: List<String> = emptyList(),
    val presets: List<String> = emptyList(),
    val roles: List<String> = emptyList(),
    val roleVals: List<Int> = emptyList()
)
data class Contact(val addr: String, val name: String, val blocked: Boolean, val favorite: Boolean)
data class IrCode(val index: Int, val label: String, val addr: Int, val cmd: Int)
data class Identity(val name: String = "node", val addr: String = "0000")
data class Status(
    val fix: Boolean = false, val lat: Double = 0.0, val lon: Double = 0.0, val sats: Int = 0,
    val batt: Int = 0, val rx: Long = 0, val fwd: Long = 0, val ch: Int = 0, val q: Int = 0,
    val name: String = "", val pres: Int = 0, val pwr: Int = 0,
    val gw: Boolean = false, val unread: Int = 0, val duty: Int = 0
)

// Talks to the cardputer's Nordic-UART-Service bridge: writes JSON commands, parses
// newline-delimited JSON events into Compose-observable state.
@SuppressLint("MissingPermission")
class BleManager(private val ctx: Context) {
    companion object {
        val NUS = UUID.fromString("6E400001-B5A3-F393-E0A9-E50E24DCCA9E")
        val NUS_RX = UUID.fromString("6E400002-B5A3-F393-E0A9-E50E24DCCA9E")
        val NUS_TX = UUID.fromString("6E400003-B5A3-F393-E0A9-E50E24DCCA9E")
        val CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }

    private val bt = ctx.getSystemService(BluetoothManager::class.java)
    private val main = Handler(Looper.getMainLooper())
    private var scanner: BluetoothLeScanner? = null
    private var gatt: BluetoothGatt? = null
    private var rxChar: BluetoothGattCharacteristic? = null
    private val rxBuf = StringBuilder()

    var conn by mutableStateOf(ConnState.Idle); private set
    var deviceName by mutableStateOf(""); private set
    val scanItems = mutableStateListOf<ScanItem>()
    val messages = mutableStateListOf<Msg>()
    val nodes = mutableStateListOf<NodeInfo>()
    val mesh = mutableStateListOf<MeshInfo>()
    val contacts = mutableStateListOf<Contact>()
    val irCodes = mutableStateListOf<IrCode>()
    val meshMessages = mutableStateListOf<MeshMsg>()
    var meshCfg by mutableStateOf(MeshCfg()); private set
    var meshOpts by mutableStateOf(MeshOpts()); private set
    var meshErr by mutableStateOf("")                 // last rejected Meshtastic setting
    var nodeInfoResult by mutableStateOf<Boolean?>(null)
    var status by mutableStateOf(Status()); private set
    var identity by mutableStateOf(Identity()); private set
    var ntpResult by mutableStateOf<Boolean?>(null)   // null = idle/pending, true/false = last outcome
    var meshTxResult by mutableStateOf<Boolean?>(null)
    var opsNote by mutableStateOf("")                 // transient feedback for fire-and-forget actions

    fun startScan() {
        scanItems.clear()
        conn = ConnState.Scanning
        scanner = bt.adapter?.bluetoothLeScanner
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        scanner?.startScan(null, settings, scanCb)
    }

    fun stopScan() {
        scanner?.stopScan(scanCb)
        if (conn == ConnState.Scanning) conn = ConnState.Idle
    }

    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val dev = result.device
            val nm = dev.name ?: result.scanRecord?.deviceName ?: return
            val hasNus = result.scanRecord?.serviceUuids?.any { it.uuid == NUS } == true
            if (nm.startsWith("LoRa-") || hasNus) main.post {
                if (scanItems.none { it.address == dev.address }) scanItems.add(ScanItem(nm, dev.address))
            }
        }
    }

    fun connect(address: String) {
        stopScan()
        conn = ConnState.Connecting
        val dev = bt.adapter?.getRemoteDevice(address) ?: return
        gatt = dev.connectGatt(ctx, false, gattCb, BluetoothDevice.TRANSPORT_LE)
    }

    fun disconnect() {
        gatt?.disconnect()
        gatt?.close()
        gatt = null
        rxChar = null
        main.post { conn = ConnState.Idle }
    }

    fun send(json: String) {
        val c = rxChar ?: return
        val g = gatt ?: return
        c.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
        @Suppress("DEPRECATION")
        run { c.value = json.toByteArray(Charsets.UTF_8); g.writeCharacteristic(c) }
    }

    fun sendText(to: String, text: String) {
        if (text.isBlank()) return
        send(JSONObject().put("c", "tx").put("to", to).put("t", text).toString())
        main.post { messages.add(Msg("me", text, 0, true)) }
    }

    fun requestNodes() { main.post { nodes.clear() }; send("{\"c\":\"get\",\"w\":\"nodes\"}") }
    fun requestMesh() { main.post { mesh.clear() }; send("{\"c\":\"get\",\"w\":\"mesh\"}") }
    fun requestRoster() { main.post { contacts.clear() }; send("{\"c\":\"get\",\"w\":\"roster\"}") }
    fun requestStatus() = send("{\"c\":\"get\",\"w\":\"status\"}")
    fun requestIrCodes() { main.post { irCodes.clear() }; send("{\"c\":\"get\",\"w\":\"ir\"}") }
    fun requestMeshCfg() = send("{\"c\":\"get\",\"w\":\"meshcfg\"}")
    fun requestMeshOpts() = send("{\"c\":\"get\",\"w\":\"meshopts\"}")

    // Push one or more Meshtastic settings. The device saves to NVS and echoes the
    // whole config back, so the UI mirrors what the device accepted rather than
    // what was typed — a rejected PSK arrives as a `merr` and leaves the key alone.
    fun setMeshCfg(
        region: Int? = null, preset: Int? = null, chan: String? = null, psk: String? = null,
        longName: String? = null, shortName: String? = null, role: Int? = null, annc: Int? = null
    ) {
        val o = JSONObject().put("c", "meshcfg")
        region?.let { o.put("region", it) }
        preset?.let { o.put("preset", it) }
        chan?.let { o.put("chan", it) }
        psk?.let { o.put("psk", it) }
        longName?.let { o.put("long", it) }
        shortName?.let { o.put("short", it) }
        role?.let { o.put("role", it) }
        annc?.let { o.put("annc", it) }
        main.post { meshErr = "" }
        send(o.toString())
    }

    // Announce ourselves on the Meshtastic channel, so we appear by name instead of
    // as a bare "!xxxxxxxx" in everyone's node list.
    fun meshAnnounce() { main.post { nodeInfoResult = null }; send("{\"c\":\"nodeinfo\"}") }

    // IR remote programming. The device owns the table (NVS); every mutation
    // echoes the whole list back, so the UI just mirrors what it receives.
    fun irSet(index: Int?, label: String, addr: Int, cmd: Int) {
        val o = JSONObject().put("c", "irset").put("label", label).put("addr", addr).put("cmd", cmd)
        if (index != null) o.put("i", index)
        main.post { irCodes.clear() }
        send(o.toString())
    }
    fun irDelete(index: Int) { main.post { irCodes.clear() }; send(JSONObject().put("c", "irdel").put("i", index).toString()) }
    fun irSend(index: Int) { send(JSONObject().put("c", "irsend").put("i", index).toString()); note("IR sent") }

    fun sendConfig(name: String?, addr: String?, region: Int?, bright: Int?,
                   vol: Int? = null, psk: String? = null,
                   wssid: String? = null, wpass: String? = null) {
        val o = JSONObject().put("c", "cfg")
        if (!name.isNullOrBlank()) o.put("name", name)
        if (!addr.isNullOrBlank()) o.put("addr", addr)
        if (region != null) o.put("region", region)
        if (bright != null) o.put("bright", bright)
        if (vol != null) o.put("vol", vol)
        if (psk != null) o.put("psk", psk)     // "" clears back to the public channel
        if (!wssid.isNullOrBlank()) { o.put("wssid", wssid); o.put("wpass", wpass ?: "") }
        send(o.toString())
    }

    // Ask the device to associate with its stored WiFi and sync UTC over SNTP.
    fun syncNtp() { main.post { ntpResult = null }; send("{\"c\":\"ntp\"}") }

    fun setPresence(p: Int) = send(JSONObject().put("c", "pres").put("p", p).toString())
    fun setGateway(on: Boolean) = send(JSONObject().put("c", "gw").put("on", if (on) 1 else 0).toString())
    fun sendBeacon() { send("{\"c\":\"beacon\"}"); note("beacon sent") }
    fun sendPing(to: String) { send(JSONObject().put("c", "ping").put("to", to).toString()); note("ping $to") }
    fun sendAlert(label: String) { send(JSONObject().put("c", "alert").put("code", 0).put("label", label).toString()); note("alert: $label") }
    fun sendDistress() { send("{\"c\":\"distress\"}"); note("DISTRESS sent") }
    fun sendCountdown(secs: Int) { send(JSONObject().put("c", "countdown").put("secs", secs).put("code", 0).toString()); note("countdown ${secs}s") }
    fun meshSendText(t: String) {
        if (t.isBlank()) return
        main.post { meshTxResult = null; meshMessages.add(MeshMsg("me", t, 0, true)) }
        send(JSONObject().put("c", "meshtx").put("t", t).toString())
    }
    fun meshSendPosition() { main.post { meshTxResult = null }; send("{\"c\":\"meshtx\",\"pos\":1}") }

    private fun note(s: String) = main.post { opsNote = s }

    private val gattCb = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, st: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) g.requestMtu(247)
            else if (newState == BluetoothProfile.STATE_DISCONNECTED) main.post { conn = ConnState.Idle }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, st: Int) { g.discoverServices() }

        override fun onServicesDiscovered(g: BluetoothGatt, st: Int) {
            val svc = g.getService(NUS) ?: return
            rxChar = svc.getCharacteristic(NUS_RX)
            val tx = svc.getCharacteristic(NUS_TX) ?: return
            g.setCharacteristicNotification(tx, true)
            tx.getDescriptor(CCCD)?.let { d ->
                @Suppress("DEPRECATION")
                run { d.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE; g.writeDescriptor(d) }
            }
            main.post { conn = ConnState.Connected; deviceName = g.device.name ?: "" }
            requestStatus()
            // The enum tables and current Meshtastic config are small and needed by
            // the Mesh tab before the user touches anything, so pull them up front.
            requestMeshOpts()
            requestMeshCfg()
        }

        // Android <13
        @Deprecated("Deprecated in Java")
        override fun onCharacteristicChanged(g: BluetoothGatt, ch: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            if (ch.uuid == NUS_TX) onBytes(ch.value)
        }

        // Android 13+
        override fun onCharacteristicChanged(g: BluetoothGatt, ch: BluetoothGattCharacteristic, value: ByteArray) {
            if (ch.uuid == NUS_TX) onBytes(value)
        }
    }

    private fun onBytes(b: ByteArray?) {
        if (b == null) return
        rxBuf.append(String(b, Charsets.UTF_8))
        var nl = rxBuf.indexOf("\n")
        while (nl >= 0) {
            val line = rxBuf.substring(0, nl)
            rxBuf.delete(0, nl + 1)
            if (line.isNotBlank()) handleLine(line)
            nl = rxBuf.indexOf("\n")
        }
    }

    private fun handleLine(line: String) {
        val o = try { JSONObject(line) } catch (e: Exception) { return }
        main.post {
            when (o.optString("e")) {
                "msg" -> messages.add(Msg(o.optString("from"), o.optString("t"), o.optInt("rssi"), false))
                "st" -> status = Status(
                    fix = o.optInt("fix") == 1, lat = o.optDouble("lat", 0.0), lon = o.optDouble("lon", 0.0),
                    sats = o.optInt("sats"), batt = o.optInt("batt"), rx = o.optLong("rx"),
                    fwd = o.optLong("fwd"), ch = o.optInt("ch"), q = o.optInt("q"),
                    name = o.optString("name"), pres = o.optInt("pres"), pwr = o.optInt("pwr"),
                    gw = o.optInt("gw") == 1, unread = o.optInt("unread"), duty = o.optInt("duty")
                )
                "nd" -> upsert(nodes, o.optString("addr")) {
                    NodeInfo(o.optString("addr"), o.optString("name"), o.optInt("batt"), o.optInt("rssi"), o.optLong("age"))
                }
                "ct" -> {
                    val addr = o.optString("addr")
                    val v = Contact(addr, o.optString("name"), o.optInt("blk") == 1, o.optInt("fav") == 1)
                    val i = contacts.indexOfFirst { it.addr == addr }
                    if (i >= 0) contacts[i] = v else contacts.add(v)
                }
                "mn" -> upsertMesh(o)
                "cfg" -> identity = Identity(o.optString("name"), o.optString("addr"))
                "ir" -> {
                    val idx = o.optInt("i")
                    val v = IrCode(idx, o.optString("label"), o.optInt("addr"), o.optInt("cmd"))
                    val at = irCodes.indexOfFirst { it.index == idx }
                    if (at >= 0) irCodes[at] = v else irCodes.add(v)
                }
                "ntp" -> ntpResult = o.optInt("ok") == 1
                "meshtx" -> meshTxResult = o.optInt("ok") == 1
                "mtxt" -> meshMessages.add(MeshMsg(o.optString("from"), o.optString("t"), o.optInt("rssi"), false))
                "nodeinfo" -> nodeInfoResult = o.optInt("ok") == 1
                "merr" -> meshErr = o.optString("msg")
                "mcfg" -> meshCfg = MeshCfg(
                    region = o.optInt("region"), preset = o.optInt("preset"),
                    chan = o.optString("chan"), psk = o.optString("psk"),
                    longName = o.optString("long"), shortName = o.optString("short"),
                    role = o.optInt("role"), annc = o.optInt("annc"),
                    freq = o.optLong("freq"), sf = o.optInt("sf"), bw = o.optInt("bw"),
                    cr = o.optInt("cr"), pwr = o.optInt("pwr"), hash = o.optInt("hash"),
                    slot = o.optInt("slot"), slots = o.optInt("slots"),
                    fits = o.optInt("fits", 1) == 1, id = o.optString("id"),
                    effName = o.optString("effname"), effLong = o.optString("efflong"),
                    effShort = o.optString("effshort")
                )
                "mopt" -> meshOpts = MeshOpts(
                    regions = o.optJSONArray("regions").toStringList(),
                    presets = o.optJSONArray("presets").toStringList(),
                    roles = o.optJSONArray("roles").toStringList(),
                    roleVals = o.optJSONArray("rolevals").toIntList()
                )
            }
        }
    }

    private fun upsert(list: MutableList<NodeInfo>, addr: String, make: () -> NodeInfo) {
        val i = list.indexOfFirst { it.addr == addr }
        val v = make()
        if (i >= 0) list[i] = v else list.add(v)
    }

    private fun upsertMesh(o: JSONObject) {
        val id = o.optString("id")
        val v = MeshInfo(
            id = id, name = o.optString("name"), short = o.optString("short"),
            lat = o.optDouble("lat", 0.0), lon = o.optDouble("lon", 0.0), hasPos = o.has("lat"),
            batt = o.optInt("batt"), voltCv = o.optInt("volt"), role = o.optString("role"),
            hw = o.optString("hw"), rssi = o.optInt("rssi"), src = o.optString("src"),
            age = o.optLong("age")
        )
        val i = mesh.indexOfFirst { it.id == id }
        if (i >= 0) mesh[i] = v else mesh.add(v)
    }
}

private fun org.json.JSONArray?.toStringList(): List<String> {
    if (this == null) return emptyList()
    return (0 until length()).map { optString(it) }
}

private fun org.json.JSONArray?.toIntList(): List<Int> {
    if (this == null) return emptyList()
    return (0 until length()).map { optInt(it) }
}
