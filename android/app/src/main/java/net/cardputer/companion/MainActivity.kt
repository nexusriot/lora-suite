package net.cardputer.companion

import android.Manifest
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Bluetooth
import androidx.compose.material.icons.filled.Email
import androidx.compose.material.icons.filled.Groups
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.SettingsRemote
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp

class MainActivity : ComponentActivity() {
    private lateinit var ble: BleManager

    private val perms = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {}

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        ble = BleManager(applicationContext)
        perms.launch(
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S)
                arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
            else
                arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        )
        setContent { App(ble) }
    }

    override fun onDestroy() {
        super.onDestroy()
        ble.disconnect()
    }
}

private enum class Dest(val label: String, val icon: ImageVector) {
    Link("Link", Icons.Filled.Bluetooth),
    Messages("Msgs", Icons.Filled.Email),
    Fleet("Fleet", Icons.Filled.Groups),
    Mesh("Mesh", Icons.Filled.Hub),
    Ops("Ops", Icons.Filled.Warning),
    Remote("Remote", Icons.Filled.SettingsRemote),
    Config("Config", Icons.Filled.Settings),
}

private val PRESENCE = listOf("Available", "Busy", "En-route", "Resting")
private val POWER = listOf("Performance", "Balanced", "Endurance", "Survival")

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun App(ble: BleManager) {
    MaterialTheme(colorScheme = darkColorScheme()) {
        var dest by remember { mutableStateOf(Dest.Link) }
        val bottom = listOf(Dest.Link, Dest.Messages, Dest.Fleet, Dest.Mesh, Dest.Ops, Dest.Remote)
        Scaffold(
            topBar = {
                TopAppBar(
                    title = { Text("LoRa  •  ${connLabel(ble.conn)}") },
                    actions = {
                        IconButton(onClick = { dest = Dest.Config }) {
                            Icon(Icons.Filled.Settings, contentDescription = "Config")
                        }
                    }
                )
            },
            bottomBar = {
                NavigationBar {
                    bottom.forEach { d ->
                        NavigationBarItem(
                            selected = dest == d,
                            onClick = { dest = d },
                            icon = { Icon(d.icon, contentDescription = d.label) },
                            label = { Text(d.label) }
                        )
                    }
                }
            }
        ) { pad ->
            Box(Modifier.padding(pad).fillMaxSize()) {
                when (dest) {
                    Dest.Link -> LinkScreen(ble)
                    Dest.Messages -> MessagesScreen(ble)
                    Dest.Fleet -> FleetScreen(ble)
                    Dest.Mesh -> MeshScreen(ble)
                    Dest.Ops -> OpsScreen(ble)
                    Dest.Remote -> RemoteScreen(ble)
                    Dest.Config -> ConfigScreen(ble)
                }
            }
        }
    }
}

private fun connLabel(c: ConnState) = when (c) {
    ConnState.Idle -> "disconnected"
    ConnState.Scanning -> "scanning"
    ConnState.Connecting -> "connecting"
    ConnState.Connected -> "connected"
}

private fun connected(ble: BleManager) = ble.conn == ConnState.Connected

@Composable
private fun LinkScreen(ble: BleManager) {
    Column(Modifier.fillMaxSize().padding(16.dp)) {
        if (connected(ble)) {
            Text("Connected to ${ble.deviceName}", style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.height(12.dp))
            Button(onClick = { ble.disconnect() }) { Text("Disconnect") }
        } else {
            Button(onClick = { ble.startScan() }, enabled = ble.conn != ConnState.Scanning) {
                Text(if (ble.conn == ConnState.Scanning) "Scanning…" else "Scan for device")
            }
            Spacer(Modifier.height(8.dp))
            Text("Tap a device to connect (enable Bluetooth on the cardputer first):",
                style = MaterialTheme.typography.bodySmall)
            LazyColumn(Modifier.fillMaxWidth()) {
                items(ble.scanItems) { d ->
                    Card(Modifier.fillMaxWidth().padding(vertical = 4.dp).clickable { ble.connect(d.address) }) {
                        Column(Modifier.padding(12.dp)) {
                            Text(d.name, style = MaterialTheme.typography.titleSmall)
                            Text(d.address, style = MaterialTheme.typography.bodySmall)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun MessagesScreen(ble: BleManager) {
    var text by remember { mutableStateOf("") }
    var dst by remember { mutableStateOf("FFFF") }
    var showContacts by remember { mutableStateOf(false) }
    val canned = listOf("ROGER", "OK", "ON MY WAY", "STANDBY", "NEGATIVE")
    Column(Modifier.fillMaxSize().padding(12.dp)) {
        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            items(ble.messages) { m ->
                Text(
                    (if (m.mine) "me → " else "${m.from} → ") + m.text +
                        (if (!m.mine && m.rssi != 0) "  (${m.rssi})" else ""),
                    color = if (m.mine) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
                    modifier = Modifier.padding(vertical = 2.dp)
                )
            }
        }
        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), verticalAlignment = Alignment.CenterVertically) {
            canned.forEach { c ->
                AssistChip(onClick = { ble.sendText(dst.ifBlank { "FFFF" }, c) }, label = { Text(c) },
                    modifier = Modifier.padding(end = 6.dp))
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(dst, { dst = it.take(4) }, label = { Text("to") }, singleLine = true, modifier = Modifier.width(90.dp))
            Spacer(Modifier.width(6.dp))
            OutlinedTextField(text, { text = it }, label = { Text("message") }, modifier = Modifier.weight(1f))
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { ble.sendText(dst.ifBlank { "FFFF" }, text); text = "" }, enabled = connected(ble)) {
                Text("Send")
            }
            Spacer(Modifier.width(8.dp))
            TextButton(onClick = { showContacts = !showContacts; if (showContacts) ble.requestRoster() }) {
                Text(if (showContacts) "Hide contacts" else "Contacts")
            }
            Spacer(Modifier.weight(1f))
            Text("FFFF = broadcast", style = MaterialTheme.typography.bodySmall)
        }
        if (showContacts) {
            LazyColumn(Modifier.fillMaxWidth().heightIn(max = 180.dp)) {
                items(ble.contacts) { c ->
                    Row(Modifier.fillMaxWidth().clickable { dst = c.addr }.padding(vertical = 6.dp)) {
                        Text(c.addr, modifier = Modifier.width(56.dp), style = MaterialTheme.typography.bodyMedium)
                        Text(c.name + (if (c.favorite) "  ★" else "") + (if (c.blocked) "  ⛔" else ""),
                            style = MaterialTheme.typography.bodyMedium)
                    }
                }
                if (ble.contacts.isEmpty()) item { Text("no contacts", style = MaterialTheme.typography.bodySmall) }
            }
        }
    }
}

@Composable
private fun FleetScreen(ble: BleManager) {
    val s = ble.status
    Column(Modifier.fillMaxSize().padding(16.dp).verticalScroll(rememberScrollState())) {
        Button(onClick = { ble.requestStatus(); ble.requestNodes() }, enabled = connected(ble)) { Text("Refresh") }
        Spacer(Modifier.height(10.dp))
        Text("Node: ${s.name}", style = MaterialTheme.typography.titleSmall)
        Text("GPS: " + if (s.fix) "fix, %d sats — %.5f, %.5f".format(s.sats, s.lat, s.lon) else "no fix")
        Text("Battery: ${s.batt}%    Duty: ${s.duty}%")
        Text("RX: ${s.rx}    relayed: ${s.fwd}    queue: ${s.q}")
        Text("Channel: ${s.ch}    Power: ${POWER.getOrElse(s.pwr) { "?" }}")
        Spacer(Modifier.height(10.dp))
        Text("My presence", style = MaterialTheme.typography.titleSmall)
        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState())) {
            PRESENCE.forEachIndexed { i, p ->
                FilterChip(selected = s.pres == i, onClick = { ble.setPresence(i) }, label = { Text(p) },
                    enabled = connected(ble), modifier = Modifier.padding(end = 6.dp))
            }
        }
        Spacer(Modifier.height(12.dp))
        Text("Nodes (${ble.nodes.size})", style = MaterialTheme.typography.titleSmall)
        ble.nodes.forEach { n ->
            Row(Modifier.fillMaxWidth().padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("${n.addr}  ${n.name}", style = MaterialTheme.typography.bodyMedium)
                    Text("${if (n.batt > 0) "${n.batt}%" else "?"}   ${n.rssi}dBm   ${n.age}s ago",
                        style = MaterialTheme.typography.bodySmall)
                }
                TextButton(onClick = { ble.sendPing(n.addr) }, enabled = connected(ble)) { Text("Ping") }
            }
        }
    }
}

private enum class MeshTab { Nodes, Chat, Network }

@Composable
private fun MeshScreen(ble: BleManager) {
    var tab by remember { mutableStateOf(MeshTab.Nodes) }
    Column(Modifier.fillMaxSize()) {
        TabRow(selectedTabIndex = tab.ordinal) {
            MeshTab.entries.forEach { t ->
                Tab(selected = tab == t, onClick = { tab = t }, text = { Text(t.name) })
            }
        }
        when (tab) {
            MeshTab.Nodes -> MeshNodesTab(ble)
            MeshTab.Chat -> MeshChatTab(ble)
            MeshTab.Network -> MeshNetworkTab(ble)
        }
    }
}

@Composable
private fun MeshNodesTab(ble: BleManager) {
    Column(Modifier.fillMaxSize().padding(16.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { ble.requestMesh() }, enabled = connected(ble)) { Text("Refresh") }
            Spacer(Modifier.width(12.dp))
            Text("${ble.mesh.size} nodes", style = MaterialTheme.typography.bodyMedium)
        }
        Spacer(Modifier.height(4.dp))
        Text("Heard over the air, or imported from meshmap.net. Read-only — these are " +
            "not peers you can address.", style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(8.dp))
        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            items(ble.mesh) { m ->
                Column(Modifier.padding(vertical = 5.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(m.name.ifBlank { "!${m.id}" }, style = MaterialTheme.typography.bodyMedium)
                        Spacer(Modifier.width(6.dp))
                        if (m.role.isNotBlank() && m.role != "?") {
                            AssistChip(onClick = {}, label = { Text(m.role, style = MaterialTheme.typography.labelSmall) })
                        }
                        Spacer(Modifier.width(6.dp))
                        Text(
                            if (m.scanned) "heard" else "imported",
                            style = MaterialTheme.typography.labelSmall,
                            color = if (m.scanned) MaterialTheme.colorScheme.primary
                                    else MaterialTheme.colorScheme.onSurfaceVariant
                        )
                    }
                    Text("!${m.id}" + (if (m.hw.isNotBlank()) "   ${m.hw}" else ""),
                        style = MaterialTheme.typography.bodySmall)
                    Text(
                        buildList {
                            add(if (m.hasPos) "%.5f, %.5f".format(m.lat, m.lon) else "no position")
                            if (m.batt > 0) add(if (m.batt > 100) "ext power" else "${m.batt}%")
                            if (m.voltCv > 0) add("%.2f V".format(m.volts))
                            if (m.scanned && m.rssi != 0) add("${m.rssi} dBm")
                            if (m.age > 0) add("${fmtAge(m.age)} ago")
                        }.joinToString("   "),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }
        }
    }
}

@Composable
private fun MeshChatTab(ble: BleManager) {
    var text by remember { mutableStateOf("") }
    val on = connected(ble)
    Column(Modifier.fillMaxSize().padding(16.dp)) {
        Text("Meshtastic chat — ${ble.meshCfg.effName.ifBlank { "channel" }}",
            style = MaterialTheme.typography.titleSmall)
        Text("Incoming text only arrives while MeshScan or MeshChat is open on the " +
            "device: one radio can't watch their channel and yours at once.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(8.dp))
        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            items(ble.meshMessages) { m ->
                Column(Modifier.padding(vertical = 3.dp)) {
                    Text(
                        (if (m.mine) "me" else "!${m.from}") + "   ${m.text}",
                        style = MaterialTheme.typography.bodyMedium,
                        color = if (m.mine) MaterialTheme.colorScheme.primary
                                else MaterialTheme.colorScheme.onSurface
                    )
                    if (!m.mine && m.rssi != 0) {
                        Text("${m.rssi} dBm", style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
        }
        HorizontalDivider(Modifier.padding(vertical = 8.dp))
        OutlinedTextField(text, { text = it }, label = { Text("message") }, modifier = Modifier.fillMaxWidth())
        Spacer(Modifier.height(6.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { ble.meshSendText(text); text = "" }, enabled = on) { Text("Send") }
            Spacer(Modifier.width(8.dp))
            OutlinedButton(onClick = { ble.meshSendPosition() }, enabled = on) { Text("Send GPS") }
            Spacer(Modifier.width(8.dp))
            ble.meshTxResult?.let { Text(if (it) "sent ✓" else "failed ✗") }
        }
    }
}

// The phone-side mirror of the device's MeshCfg screen. Every change is pushed to
// the device, which persists it and echoes the whole config back — so the fields
// below always show what the device accepted, not what was typed.
@Composable
private fun MeshNetworkTab(ble: BleManager) {
    val cfg = ble.meshCfg
    val opts = ble.meshOpts
    val on = connected(ble)

    var chan by remember(cfg.chan) { mutableStateOf(cfg.chan) }
    var psk by remember(cfg.psk) { mutableStateOf(cfg.psk) }
    var longName by remember(cfg.longName) { mutableStateOf(cfg.longName) }
    var shortName by remember(cfg.shortName) { mutableStateOf(cfg.shortName) }

    Column(Modifier.fillMaxSize().padding(16.dp).verticalScroll(rememberScrollState())) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { ble.requestMeshOpts(); ble.requestMeshCfg() }, enabled = on) { Text("Reload") }
            Spacer(Modifier.width(12.dp))
            Text(cfg.id, style = MaterialTheme.typography.bodyMedium)
        }

        if (ble.meshErr.isNotBlank()) {
            Spacer(Modifier.height(8.dp))
            Text(ble.meshErr, color = MaterialTheme.colorScheme.error)
        }

        Spacer(Modifier.height(12.dp))
        Text("On air", style = MaterialTheme.typography.titleSmall)
        Text("%.4f MHz   SF%d %dk 4/%d   %d dBm".format(
            cfg.freqMhz, cfg.sf, cfg.bw / 1000, cfg.cr, cfg.pwr),
            style = MaterialTheme.typography.bodyMedium)
        Text("channel \"${cfg.effName}\"   slot ${cfg.slot}/${cfg.slots}   hash %02X".format(cfg.hash),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        if (!cfg.fits) {
            Text("This preset is wider than the whole ${cfg.let { opts.regions.getOrNull(it.region) ?: "" }} " +
                "allocation — there is no legal channel for it here.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.error)
        }

        Spacer(Modifier.height(14.dp))
        ChoiceRow("Region", opts.regions, cfg.region, on) { ble.setMeshCfg(region = it) }
        Spacer(Modifier.height(10.dp))
        ChoiceRow("Preset", opts.presets, cfg.preset, on) { ble.setMeshCfg(preset = it) }
        Text("Presets differ in bandwidth as well as spreading factor — a node on " +
            "another preset is inaudible, not just slower.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)

        Spacer(Modifier.height(14.dp))
        Text("Channel", style = MaterialTheme.typography.titleSmall)
        OutlinedTextField(chan, { chan = it.take(12) }, label = { Text("name (blank = preset default)") },
            singleLine = true, modifier = Modifier.fillMaxWidth())
        Spacer(Modifier.height(6.dp))
        OutlinedTextField(psk, { psk = it }, label = { Text("PSK (base64)") },
            singleLine = true, modifier = Modifier.fillMaxWidth())
        Text("AQ== is the public default · AA== disables encryption · a 24-char key " +
            "is AES-128, 44-char is AES-256.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(6.dp))
        Button(onClick = { ble.setMeshCfg(chan = chan, psk = psk) }, enabled = on) { Text("Apply channel") }

        Spacer(Modifier.height(14.dp))
        Text("Identity", style = MaterialTheme.typography.titleSmall)
        Text("Without a NodeInfo announce you appear as a bare ${cfg.id} everywhere.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(6.dp))
        OutlinedTextField(longName, { longName = it.take(19) }, label = { Text("long name") },
            singleLine = true, modifier = Modifier.fillMaxWidth())
        Spacer(Modifier.height(6.dp))
        OutlinedTextField(shortName, { shortName = it.take(4) }, label = { Text("short name (max 4)") },
            singleLine = true, modifier = Modifier.width(180.dp))
        Text("announcing as ${cfg.effShort} (${cfg.effLong})",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(6.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { ble.setMeshCfg(longName = longName, shortName = shortName) }, enabled = on) {
                Text("Apply names")
            }
            Spacer(Modifier.width(8.dp))
            OutlinedButton(onClick = { ble.meshAnnounce() }, enabled = on) { Text("Announce now") }
            Spacer(Modifier.width(8.dp))
            ble.nodeInfoResult?.let { Text(if (it) "sent ✓" else "failed ✗") }
        }

        Spacer(Modifier.height(14.dp))
        val roleIdx = opts.roleVals.indexOf(cfg.role).coerceAtLeast(0)
        ChoiceRow("Role", opts.roles, roleIdx, on) { i ->
            opts.roleVals.getOrNull(i)?.let { ble.setMeshCfg(role = it) }
        }
        Text("MUTE is honest for this device — it does not rebroadcast Meshtastic traffic.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)

        Spacer(Modifier.height(14.dp))
        val anncOpts = listOf(0, 15, 30, 60)
        ChoiceRow("Auto-announce", anncOpts.map { if (it == 0) "off" else "${it}m" },
            anncOpts.indexOf(cfg.annc).coerceAtLeast(0), on) { ble.setMeshCfg(annc = anncOpts[it]) }
        Text("Each announce retunes the radio, so the device is briefly deaf to your " +
            "own mesh. Off by default.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
        Spacer(Modifier.height(16.dp))
    }
}

// A labelled row of single-choice chips. Labels come from the device's own tables.
@Composable
private fun ChoiceRow(label: String, items: List<String>, selected: Int, enabled: Boolean,
                      onPick: (Int) -> Unit) {
    Text(label, style = MaterialTheme.typography.titleSmall)
    Row(Modifier.horizontalScroll(rememberScrollState()), verticalAlignment = Alignment.CenterVertically) {
        if (items.isEmpty()) {
            Text("—", style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        items.forEachIndexed { i, name ->
            FilterChip(
                selected = i == selected,
                onClick = { if (enabled) onPick(i) },
                enabled = enabled,
                label = { Text(name) }
            )
            Spacer(Modifier.width(6.dp))
        }
    }
}

private fun fmtAge(s: Long) = when {
    s < 60 -> "${s}s"
    s < 3600 -> "${s / 60}m"
    else -> "${s / 3600}h"
}

@Composable
private fun OpsScreen(ble: BleManager) {
    var pingTo by remember { mutableStateOf("FFFF") }
    var alertLabel by remember { mutableStateOf("HELP") }
    var cd by remember { mutableStateOf("60") }
    var armDistress by remember { mutableStateOf(false) }
    val on = connected(ble)
    Column(Modifier.fillMaxSize().padding(16.dp).verticalScroll(rememberScrollState())) {
        if (ble.opsNote.isNotBlank()) {
            Text(ble.opsNote, color = MaterialTheme.colorScheme.primary)
            Spacer(Modifier.height(8.dp))
        }

        Text("Beacon", style = MaterialTheme.typography.titleSmall)
        Button(onClick = { ble.sendBeacon() }, enabled = on) { Text("Broadcast my GPS position") }
        Spacer(Modifier.height(14.dp))

        Text("Ping a node", style = MaterialTheme.typography.titleSmall)
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(pingTo, { pingTo = it.take(4) }, label = { Text("addr") }, singleLine = true, modifier = Modifier.width(110.dp))
            Spacer(Modifier.width(8.dp))
            Button(onClick = { ble.sendPing(pingTo.ifBlank { "FFFF" }) }, enabled = on) { Text("Ping") }
        }
        Spacer(Modifier.height(14.dp))

        Text("Alert (pager)", style = MaterialTheme.typography.titleSmall)
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(alertLabel, { alertLabel = it.take(11) }, label = { Text("label") }, singleLine = true, modifier = Modifier.weight(1f))
            Spacer(Modifier.width(8.dp))
            Button(onClick = { ble.sendAlert(alertLabel.ifBlank { "ALERT" }) }, enabled = on) { Text("Send") }
        }
        Spacer(Modifier.height(14.dp))

        Text("Countdown timer", style = MaterialTheme.typography.titleSmall)
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(cd, { cd = it.filter { c -> c.isDigit() }.take(5) }, label = { Text("seconds") },
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number), singleLine = true, modifier = Modifier.width(140.dp))
            Spacer(Modifier.width(8.dp))
            Button(onClick = { ble.sendCountdown(cd.toIntOrNull() ?: 0) }, enabled = on) { Text("Start (mesh)") }
        }
        Text("Needs the device to hold UTC (GPS or NTP).", style = MaterialTheme.typography.bodySmall)
        Spacer(Modifier.height(14.dp))

        Text("Gateway (USB uplink)", style = MaterialTheme.typography.titleSmall)
        Row(verticalAlignment = Alignment.CenterVertically) {
            Switch(checked = ble.status.gw, onCheckedChange = { ble.setGateway(it) }, enabled = on)
            Spacer(Modifier.width(8.dp))
            Text(if (ble.status.gw) "on" else "off")
        }
        Spacer(Modifier.height(20.dp))

        HorizontalDivider()
        Spacer(Modifier.height(12.dp))
        Text("Distress / Mayday", style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.error)
        if (!armDistress) {
            OutlinedButton(onClick = { armDistress = true }, enabled = on) { Text("Send distress…") }
        } else {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Button(onClick = { ble.sendDistress(); armDistress = false },
                    colors = ButtonDefaults.buttonColors(containerColor = MaterialTheme.colorScheme.error)) {
                    Text("CONFIRM DISTRESS")
                }
                Spacer(Modifier.width(8.dp))
                TextButton(onClick = { armDistress = false }) { Text("Cancel") }
            }
        }
    }
}

// Programs the device's IR code table. The device owns the list (persisted in
// NVS); this edits it and fires codes.
@Composable
private fun RemoteScreen(ble: BleManager) {
    var label by remember { mutableStateOf("") }
    var addr by remember { mutableStateOf("") }
    var cmd by remember { mutableStateOf("") }
    var editing by remember { mutableStateOf<Int?>(null) }
    val on = connected(ble)

    LaunchedEffect(ble.conn) { if (on) ble.requestIrCodes() }

    Column(Modifier.fillMaxSize().padding(16.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("IR remote", style = MaterialTheme.typography.titleSmall)
            Spacer(Modifier.weight(1f))
            TextButton(onClick = { ble.requestIrCodes() }, enabled = on) { Text("Refresh") }
        }
        Text("Tap a code to transmit it from the device.", style = MaterialTheme.typography.bodySmall)
        if (ble.opsNote.isNotBlank()) Text(ble.opsNote, color = MaterialTheme.colorScheme.primary)

        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            items(ble.irCodes) { c ->
                Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f).clickable(enabled = on) { ble.irSend(c.index) }) {
                        Text(c.label, style = MaterialTheme.typography.bodyMedium)
                        Text("addr %02X  cmd %02X".format(c.addr, c.cmd), style = MaterialTheme.typography.bodySmall)
                    }
                    TextButton(onClick = {
                        editing = c.index
                        label = c.label
                        addr = "%02X".format(c.addr)
                        cmd = "%02X".format(c.cmd)
                    }) { Text("Edit") }
                    TextButton(onClick = { ble.irDelete(c.index) }, enabled = on) { Text("Del") }
                }
            }
            if (ble.irCodes.isEmpty()) item {
                Text("no codes on device", style = MaterialTheme.typography.bodySmall)
            }
        }

        HorizontalDivider(Modifier.padding(vertical = 8.dp))
        Text(if (editing == null) "Add a code" else "Edit code ${editing!! + 1}",
            style = MaterialTheme.typography.titleSmall)
        OutlinedTextField(label, { label = it.take(11) }, label = { Text("label") }, singleLine = true,
            modifier = Modifier.fillMaxWidth())
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(addr, { addr = it.filter { c -> c.isDigit() || c in "abcdefABCDEF" }.take(2) },
                label = { Text("addr hex") }, singleLine = true, modifier = Modifier.weight(1f))
            Spacer(Modifier.width(8.dp))
            OutlinedTextField(cmd, { cmd = it.filter { c -> c.isDigit() || c in "abcdefABCDEF" }.take(2) },
                label = { Text("cmd hex") }, singleLine = true, modifier = Modifier.weight(1f))
        }
        Row(Modifier.padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Button(
                onClick = {
                    val a = addr.toIntOrNull(16) ?: 0
                    val c = cmd.toIntOrNull(16) ?: 0
                    ble.irSet(editing, label.ifBlank { "code" }, a, c)
                    editing = null; label = ""; addr = ""; cmd = ""
                },
                enabled = on && cmd.isNotBlank()
            ) { Text(if (editing == null) "Add" else "Save") }
            if (editing != null) {
                Spacer(Modifier.width(8.dp))
                TextButton(onClick = { editing = null; label = ""; addr = ""; cmd = "" }) { Text("Cancel") }
            }
        }
    }
}

@Composable
private fun ConfigScreen(ble: BleManager) {
    var name by remember { mutableStateOf("") }
    var addr by remember { mutableStateOf("") }
    var bright by remember { mutableStateOf("") }
    var vol by remember { mutableStateOf("") }
    var psk by remember { mutableStateOf("") }
    var region by remember { mutableIntStateOf(-1) }
    var ssid by remember { mutableStateOf("") }
    var pass by remember { mutableStateOf("") }
    val regions = listOf("EU868", "US915", "AS923")
    Column(Modifier.fillMaxSize().padding(16.dp).verticalScroll(rememberScrollState())) {
        Text("Current: ${ble.identity.name} / ${ble.identity.addr}", style = MaterialTheme.typography.bodySmall)
        OutlinedTextField(name, { name = it }, label = { Text("callsign / name") }, singleLine = true, modifier = Modifier.fillMaxWidth())
        OutlinedTextField(addr, { addr = it.take(4) }, label = { Text("address (hex, e.g. 1A2B)") }, singleLine = true, modifier = Modifier.fillMaxWidth())
        OutlinedTextField(bright, { bright = it.filter { c -> c.isDigit() }.take(3) }, label = { Text("brightness 0-255") },
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number), singleLine = true, modifier = Modifier.fillMaxWidth())
        OutlinedTextField(vol, { vol = it.filter { c -> c.isDigit() }.take(3) }, label = { Text("volume 0-255") },
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number), singleLine = true, modifier = Modifier.fillMaxWidth())
        Spacer(Modifier.height(8.dp))
        Text("Region:")
        Row {
            regions.forEachIndexed { i, r ->
                FilterChip(selected = region == i, onClick = { region = if (region == i) -1 else i },
                    label = { Text(r) }, modifier = Modifier.padding(end = 6.dp))
            }
        }
        Spacer(Modifier.height(12.dp))
        Button(
            onClick = {
                ble.sendConfig(
                    name.ifBlank { null }, addr.ifBlank { null },
                    if (region >= 0) region else null, bright.toIntOrNull(), vol.toIntOrNull(),
                    null, ssid.ifBlank { null }, pass
                )
            },
            enabled = connected(ble)
        ) { Text("Apply to device") }

        Spacer(Modifier.height(20.dp))
        HorizontalDivider()
        Spacer(Modifier.height(12.dp))
        Text("Channel encryption", style = MaterialTheme.typography.titleSmall)
        OutlinedTextField(psk, { psk = it }, label = { Text("channel PSK (blank = public)") }, singleLine = true, modifier = Modifier.fillMaxWidth())
        Button(onClick = { ble.sendConfig(null, null, null, null, null, psk) }, enabled = connected(ble)) { Text("Set channel key") }

        Spacer(Modifier.height(20.dp))
        HorizontalDivider()
        Spacer(Modifier.height(12.dp))
        Text("WiFi (for NTP time sync)", style = MaterialTheme.typography.titleSmall)
        OutlinedTextField(ssid, { ssid = it }, label = { Text("WiFi SSID") }, singleLine = true, modifier = Modifier.fillMaxWidth())
        OutlinedTextField(pass, { pass = it }, label = { Text("WiFi password") },
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password), singleLine = true, modifier = Modifier.fillMaxWidth())
        Text("Saved with Apply above. Sync fetches UTC over SNTP (~10 s).", style = MaterialTheme.typography.bodySmall)
        Spacer(Modifier.height(8.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Button(onClick = { ble.syncNtp() }, enabled = connected(ble)) { Text("Sync time (NTP)") }
            Spacer(Modifier.width(10.dp))
            ble.ntpResult?.let { Text(if (it) "synced ✓" else "failed ✗") }
        }
    }
}
