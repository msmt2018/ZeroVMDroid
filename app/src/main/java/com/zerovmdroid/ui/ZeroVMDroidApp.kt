package com.zerovmdroid.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

private val Green = Color(0xFF16A765)
private val Canvas = Color(0xFFF1F5F2)
private val Ink = Color(0xFF1C2822)
private val Muted = Color(0xFF738078)

private enum class Screen { Home, Import, Configure, Compatibility, Console, Settings }

@Composable
fun ZeroVMDroidApp() {
    var screen by remember { mutableStateOf(Screen.Home) }
    var rom by remember { mutableStateOf("Android 14 GSI") }
    var imported by remember { mutableStateOf(false) }
    var running by remember { mutableStateOf(false) }
    var vmName by remember { mutableStateOf("ZeroVM") }
    var ram by remember { mutableFloatStateOf(4096f) }
    var cpu by remember { mutableFloatStateOf(4f) }
    var backend by remember { mutableStateOf("Auto detect") }

    MaterialTheme(colorScheme = lightColorScheme(primary = Green, background = Canvas, surface = Color.White, onSurface = Ink)) {
        Scaffold(containerColor = Canvas, bottomBar = {
            NavigationBar(containerColor = Color.White) {
                NavItem("Home", "⌂", screen == Screen.Home) { screen = Screen.Home }
                NavItem("ROM", "▣", screen == Screen.Import) { screen = Screen.Import }
                NavItem("VM", "◉", screen == Screen.Configure || screen == Screen.Console) { screen = if (running) Screen.Console else Screen.Configure }
                NavItem("Settings", "⚙", screen == Screen.Settings) { screen = Screen.Settings }
            }
        }) { padding ->
            Box(Modifier.fillMaxSize().padding(padding)) {
                when (screen) {
                    Screen.Home -> HomeScreen(vmName, rom, imported, running,
                        { screen = Screen.Import }, { screen = Screen.Configure },
                        { running = true; screen = Screen.Console }, { running = false; screen = Screen.Home },
                        { screen = Screen.Compatibility })
                    Screen.Import -> ImportScreen(rom, { rom = it }, imported,
                        { imported = true; screen = Screen.Compatibility }, { screen = Screen.Home })
                    Screen.Configure -> ConfigureScreen(vmName, { vmName = it }, ram, { ram = it }, cpu, { cpu = it },
                        backend, { backend = it }, imported, { running = true; screen = Screen.Console }, { screen = Screen.Home })
                    Screen.Compatibility -> CompatibilityScreen(rom, imported, { screen = Screen.Import }, { screen = Screen.Configure })
                    Screen.Console -> ConsoleScreen(vmName, rom, { running = false; screen = Screen.Home })
                    Screen.Settings -> SettingsScreen()
                }
            }
        }
    }
}

@Composable
private fun RowScope.NavItem(label: String, glyph: String, selected: Boolean, action: () -> Unit) {
    NavigationBarItem(selected, action, icon = { Text(glyph, color = if (selected) Green else Muted, fontSize = 22.sp) }, label = { Text(label, fontSize = 11.sp) })
}

@Composable
private fun HomeScreen(name: String, rom: String, imported: Boolean, running: Boolean,
                       import: () -> Unit, configure: () -> Unit, start: () -> Unit, stop: () -> Unit, report: () -> Unit) {
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(18.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
        item { Column {
            Text("ZeroVMDroid", fontSize = 25.sp, fontWeight = FontWeight.Bold)
            Text("Android virtual environment", color = Muted, fontSize = 13.sp)
        } }
        item { Card(shape = RoundedCornerShape(24.dp)) {
            Column(Modifier.fillMaxWidth().padding(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(62.dp).background(Color(0xFFE5F5EC), CircleShape), contentAlignment = Alignment.Center) { Text("◉", color = Green, fontSize = 30.sp) }
                    Spacer(Modifier.width(12.dp))
                    Column(Modifier.weight(1f)) {
                        Text(name, fontWeight = FontWeight.Bold, fontSize = 19.sp)
                        Text(rom, color = Muted, fontSize = 12.sp)
                        Text(if (running) "Guest active" else "Virtual machine stopped", color = if (running) Green else Muted, fontSize = 12.sp)
                    }
                    Pill(if (running) "RUNNING" else "READY", Green)
                }
                HorizontalDivider(color = Canvas)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Metric("CPU", "4 cores", Modifier.weight(1f)); Metric("RAM", "4 GB", Modifier.weight(1f)); Metric("Display", "1080p", Modifier.weight(1f))
                }
                Button(onClick = if (running) stop else start, modifier = Modifier.fillMaxWidth(), shape = RoundedCornerShape(14.dp)) { Text(if (running) "Stop virtual machine" else "Start virtual machine") }
                OutlinedButton(onClick = configure, modifier = Modifier.fillMaxWidth(), shape = RoundedCornerShape(14.dp)) { Text("VM configuration") }
            }
        } }
        item { Heading("System image") }
        item { Card(shape = RoundedCornerShape(20.dp)) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("▣  " + rom, fontWeight = FontWeight.SemiBold)
                Text(if (imported) "Imported · compatibility scan pending" else "No image imported", color = Muted, fontSize = 12.sp)
                OutlinedButton(onClick = import, modifier = Modifier.fillMaxWidth()) { Text("Import ROM / GSI") }
                TextButton(onClick = report) { Text("Compatibility report  →") }
            }
        } }
        item { Heading("Guest startup checklist") }
        item { Card(colors = CardDefaults.cardColors(containerColor = Color(0xFFE4F3E9)), shape = RoundedCornerShape(18.dp)) {
            Column(Modifier.padding(16.dp)) {
                CheckLine("Image metadata parsed", imported)
                CheckLine("Guest kernel and ramdisk matched", false)
                CheckLine("Virtual devices initialized", false)
                CheckLine("Android framework ready", running)
            }
        } }
        item { Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Quick("Import", "▣", Modifier.weight(1f), import)
            Quick("Configure", "⚙", Modifier.weight(1f), configure)
            Quick("Report", "✓", Modifier.weight(1f), report)
        } }
    }
}

@Composable
private fun ImportScreen(rom: String, select: (String) -> Unit, imported: Boolean, analyze: () -> Unit, back: () -> Unit) {
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item { Header("Import system image", "Select a ROM/GSI for inspection", back) }
        item { Card(shape = RoundedCornerShape(20.dp)) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Heading("From device storage")
                Text("File picker integration is pending. The real import pipeline must preserve source bytes and calculate SHA-256 before unpacking.", color = Muted, fontSize = 12.sp)
                Button(onClick = { select("Local ROM package") }, modifier = Modifier.fillMaxWidth()) { Text("Browse files (UI stub)") }
            }
        } }
        listOf("Android 14 GSI", "Android 13 GSI", "Android 12 GSI", "Local ROM package").forEach { candidate ->
            item { Card(Modifier.fillMaxWidth().clickable { select(candidate) }, shape = RoundedCornerShape(18.dp),
                colors = CardDefaults.cardColors(containerColor = if (rom == candidate) Color(0xFFE6F5EC) else Color.White)) {
                Row(Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text("▣", color = Green, fontSize = 25.sp)
                    Spacer(Modifier.width(12.dp))
                    Column(Modifier.weight(1f)) {
                        Text(candidate, fontWeight = FontWeight.SemiBold)
                        Text(if (candidate == "Local ROM package") "ZIP / payload / super.img" else candidate.replace(" GSI", " · arm64 · system image"), color = Muted, fontSize = 12.sp)
                    }
                    RadioButton(rom == candidate, { select(candidate) })
                }
            } }
        }
        item { Button(onClick = analyze, modifier = Modifier.fillMaxWidth()) { Text(if (imported) "Analyze again" else "Continue to compatibility scan") } }
    }
}

@Composable
private fun ConfigureScreen(name: String, setName: (String) -> Unit, ram: Float, setRam: (Float) -> Unit,
                            cpu: Float, setCpu: (Float) -> Unit, backend: String, setBackend: (String) -> Unit,
                            imported: Boolean, launch: () -> Unit, back: () -> Unit) {
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item { Header("VM configuration", "Profile and virtual device setup", back) }
        item { Card(shape = RoundedCornerShape(20.dp)) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Heading("General")
                OutlinedTextField(name, setName, label = { Text("VM name") }, modifier = Modifier.fillMaxWidth(), singleLine = true)
                ReadField("Guest boot artifacts", "Kernel / DTB / ramdisk must be compatible")
                ReadField("Storage model", "Read-only base image + isolated CoW userdata")
            }
        } }
        item { Card(shape = RoundedCornerShape(20.dp)) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Heading("Resources")
                Text("Memory: " + ram.toInt() + " MB")
                Slider(ram, setRam, valueRange = 1024f..8192f, steps = 6)
                Text("vCPU: " + cpu.toInt())
                Slider(cpu, setCpu, valueRange = 1f..8f, steps = 6)
            }
        } }
        item { Card(shape = RoundedCornerShape(20.dp)) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Heading("Runtime backend")
                DropdownChoice(backend, listOf("Auto detect", "AVF/KVM (authorized only)", "QEMU TCG", "A2 software engine", "A1 shared-kernel container"), setBackend)
                ReadField("Display", "Virtual display profile · resolution selector planned")
                ReadField("Devices", "VirtIO storage / network / input / display")
            }
        } }
        item { Card(colors = CardDefaults.cardColors(containerColor = Color(0xFFE6F5EC)), shape = RoundedCornerShape(18.dp)) {
            Column(Modifier.padding(14.dp)) {
                Heading("Preflight gate")
                Text("Production launch must be blocked until host capabilities, image compatibility, kernel artifacts and device model are validated. This prototype launch action is simulated.", color = Muted, fontSize = 12.sp)
            }
        } }
        item { Button(onClick = launch, enabled = imported, modifier = Modifier.fillMaxWidth()) { Text("Create profile / Launch demo") } }
    }
}

@Composable
private fun CompatibilityScreen(rom: String, imported: Boolean, back: () -> Unit, configure: () -> Unit) {
    val items = listOf("Image format and sparse metadata", "System / dynamic partition map", "Android SDK / ABI / build fingerprint", "AVB / vbmeta chain", "AVF APEX and virtualization userspace", "Guest kernel / DTB / ramdisk match", "VINTF / HAL / gralloc generation", "VirtIO and graphics profile")
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item { Header("Compatibility report", "Host capability and ROM preflight", back) }
        item { Card(shape = RoundedCornerShape(20.dp)) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(rom, fontSize = 18.sp, fontWeight = FontWeight.Bold)
                Pill(if (imported) "ANALYSIS PENDING" else "NOT IMPORTED", Muted)
                Text("UI prototype only. Analyzer integration will populate detected values, warnings and hard blockers.", color = Muted, fontSize = 12.sp)
            }
        } }
        items.forEach { entry -> item { Row(Modifier.fillMaxWidth().background(Color.White, RoundedCornerShape(14.dp)).padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("◌", color = Green, fontSize = 20.sp); Spacer(Modifier.width(10.dp)); Text(entry, fontSize = 13.sp)
        } } }
        item { Button(onClick = configure, enabled = imported, modifier = Modifier.fillMaxWidth()) { Text("Configure VM") } }
    }
}

@Composable
private fun ConsoleScreen(name: String, rom: String, stop: () -> Unit) {
    var stage by remember { mutableIntStateOf(2) }
    val stages = listOf("Profile prepared", "Artifacts checked", "VM created", "Guest kernel boot", "Android init", "System services", "Android ready")
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item { Card(colors = CardDefaults.cardColors(containerColor = Color(0xFF101612)), shape = RoundedCornerShape(22.dp)) {
            Column(Modifier.fillMaxWidth().padding(20.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                Box(Modifier.size(84.dp).background(Color(0xFF173D2B), CircleShape), contentAlignment = Alignment.Center) { Text("◉", color = Green, fontSize = 40.sp) }
                Text(name, color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold)
                Text(rom, color = Color(0xFFB8C7BD), fontSize = 12.sp)
                Spacer(Modifier.height(12.dp))
                LinearProgressIndicator(progress = { stage / (stages.lastIndex.toFloat()) }, modifier = Modifier.fillMaxWidth())
                Text("BOOT STAGE " + (stage + 1) + "/" + stages.size, color = Color(0xFFB8C7BD), fontSize = 11.sp)
            }
        } }
        item { Heading("Boot pipeline") }
        stages.forEachIndexed { index, label -> item { Row(Modifier.fillMaxWidth().background(Color.White, RoundedCornerShape(14.dp)).padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
            Pill(if (index < stage) "DONE" else if (index == stage) "ACTIVE" else "WAIT", if (index <= stage) Green else Muted)
            Spacer(Modifier.width(12.dp)); Text(label, fontWeight = FontWeight.Medium)
        } } }
        item { Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = { stage = (stage - 1).coerceAtLeast(0) }, modifier = Modifier.weight(1f)) { Text("Previous") }
            Button(onClick = { stage = (stage + 1).coerceAtMost(stages.lastIndex) }, modifier = Modifier.weight(1f)) { Text("Next stage") }
        } }
        item { Card(colors = CardDefaults.cardColors(containerColor = Color(0xFF101612)), shape = RoundedCornerShape(16.dp)) {
            Column(Modifier.padding(14.dp)) {
                Text("Serial / runtime log", color = Green, fontWeight = FontWeight.SemiBold)
                Text("[demo] waiting for backend event stream. No real Guest kernel is attached.", color = Color(0xFFB8C7BD), fontSize = 12.sp)
            }
        } }
        item { Button(onClick = stop, modifier = Modifier.fillMaxWidth(), colors = ButtonDefaults.buttonColors(containerColor = Color(0xFFB53A36))) { Text("Stop VM") } }
    }
}

@Composable
private fun SettingsScreen() {
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item { Header("Settings", "Runtime preferences and integrations", {}) }
        listOf("Runtime · backend policy, memory limits, boot timeout, logs",
            "Integration · ADB bridge, optional Shizuku, shared files, network",
            "Appearance · Material 3 theme, dynamic color, language, density",
            "About · licenses, engine version, compatibility database").forEach { item { Card(shape = RoundedCornerShape(18.dp)) {
            Text(it, Modifier.padding(16.dp), fontWeight = FontWeight.Medium)
        } } }
    }
}

@Composable private fun Header(title: String, subtitle: String, back: () -> Unit) {
    Column(Modifier.padding(bottom = 4.dp)) {
        TextButton(onClick = back) { Text("‹ Back") }
        Text(title, fontSize = 24.sp, fontWeight = FontWeight.Bold)
        Text(subtitle, color = Muted, fontSize = 13.sp)
    }
}
@Composable private fun Heading(text: String) { Text(text, fontSize = 16.sp, fontWeight = FontWeight.SemiBold, color = Ink) }
@Composable private fun Pill(text: String, tint: Color) { Surface(color = tint.copy(alpha = 0.12f), shape = RoundedCornerShape(50)) { Text(text, Modifier.padding(horizontal = 10.dp, vertical = 5.dp), color = tint, fontSize = 10.sp, fontWeight = FontWeight.Bold) } }
@Composable private fun Metric(label: String, value: String, modifier: Modifier = Modifier) { Column(modifier.background(Canvas, RoundedCornerShape(12.dp)).padding(10.dp)) { Text(label, color = Muted, fontSize = 10.sp); Text(value, fontWeight = FontWeight.SemiBold, fontSize = 12.sp) } }
@Composable private fun Quick(label: String, icon: String, modifier: Modifier = Modifier, action: () -> Unit) { Card(modifier.clickable(onClick = action), shape = RoundedCornerShape(16.dp)) { Column(Modifier.fillMaxWidth().padding(12.dp), horizontalAlignment = Alignment.CenterHorizontally) { Text(icon, color = Green, fontSize = 24.sp); Text(label, fontSize = 11.sp) } } }
@Composable private fun CheckLine(text: String, checked: Boolean) { Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 3.dp)) { Text(if (checked) "✓" else "○", color = if (checked) Green else Muted); Spacer(Modifier.width(8.dp)); Text(text, fontSize = 12.sp) } }
@Composable private fun ReadField(label: String, value: String) { Column { Text(label, color = Muted, fontSize = 11.sp); Text(value, fontSize = 14.sp, fontWeight = FontWeight.Medium) } }
@Composable private fun DropdownChoice(value: String, options: List<String>, onPick: (String) -> Unit) {
    var expanded by remember { mutableStateOf(false) }
    ExposedDropdownMenuBox(expanded, { expanded = it }) {
        OutlinedTextField(value, {}, readOnly = true, label = { Text("Backend") }, trailingIcon = { ExposedDropdownMenuDefaults.TrailingIcon(expanded) }, modifier = Modifier.fillMaxWidth().menuAnchor())
        ExposedDropdownMenu(expanded, { expanded = false }) { options.forEach { DropdownMenuItem(text = { Text(it) }, onClick = { onPick(it); expanded = false }) } }
    }
}
