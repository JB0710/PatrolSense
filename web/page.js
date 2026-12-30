import { ESPLoader, Transport } from "esptool-js";
const $ = (id) => document.getElementById(id);
const FW = JSON.parse($("firmware").textContent);
const bytes = (b64) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
const log = (s) => { $("log").textContent += s + "\n"; $("log").scrollTop = 1e9; };
const say = (s, kind = "") => { $("status").textContent = s; $("status").className = kind; };

if (!("serial" in navigator)) {
  $("go").disabled = true;
  say("This browser can't talk to USB serial devices. Open this file in Chrome or Edge on a computer.", "bad");
}

function explain(e) {
  const m = String(e?.message || e);
  if (e?.name === "NotFoundError") return "No port was chosen. Plug the board in, then try again. If no port is listed, install the CP210x USB driver.";
  if (/open|in use|access/i.test(m) && /port/i.test(m)) return "The port is busy. Close any other program or tab using it, then try again.";
  if (/connect|sync|timeout|timed out|packet/i.test(m)) return "The board didn't answer. Hold BOOT, tap RESET, release BOOT, then try again.";
  return "Install failed: " + m;
}

$("go").onclick = async () => {
  let transport;
  $("go").disabled = true;
  $("bar").style.width = "0";
  $("log").textContent = "";
  try {
    say("Choose the board's port in the browser prompt.");
    const port = await navigator.serial.requestPort();
    transport = new Transport(port, false);
    const loader = new ESPLoader({
      transport, baudrate: Number($("baud").value), romBaudrate: 115200,
      terminal: { clean() {}, writeLine: log, write: (s) => log(s) },
    });
    // esptool-js 0.8.1 reads a classic-ESP32 register for the chip revision even
    // on an S3, which can crash the chip's loader. The value isn't needed there.
    const detect = loader.detectChip.bind(loader);
    loader.detectChip = async (...args) => {
      await detect(...args);
      if (loader.chip.CHIP_NAME !== "ESP32") loader.chip.getChipRevision = undefined;
    };
    say("Connecting…");
    await loader.main();
    const chip = loader.chip.CHIP_NAME;
    const fw = FW[chip];
    if (!fw) throw new Error(`this is an ${chip}, and only the ESP32-DIV v1 and v2 are supported.`);
    say(`Found ${fw.name}. Installing. Keep it plugged in.`);
    const files = fw.parts.map((p) => ({ address: p.address, data: bytes(p.data) }));
    const total = files.reduce((n, f) => n + f.data.length, 0);
    const before = files.map((_, i) => files.slice(0, i).reduce((n, f) => n + f.data.length, 0));
    await loader.writeFlash({
      fileArray: files, flashMode: "keep", flashFreq: "keep", flashSize: "keep",
      eraseAll: $("erase").checked, compress: true,
      reportProgress: (i, done) => { $("bar").style.width = Math.min(100, (100 * (before[i] + done)) / total) + "%"; },
    });
    await loader.after("hard_reset");
    $("bar").style.width = "100%";
    say("Installed. The board is restarting into PatrolSense. If the screen stays dark, tap RESET.", "good");
  } catch (e) {
    log(String(e?.stack || e));
    say(explain(e), "bad");
  } finally {
    try { await transport?.disconnect(); } catch {}
    $("go").disabled = false;
  }
};
