// Generates docs/wiring/wiring-diagram.svg from the firmware's pin maps, so the
// drawing can never disagree with the code. Every GPIO number, PCF8574 bit,
// I2C address, baud rate and the shunt value is read from:
//   firmware/main-controller/include/pins.h, config.h
//   firmware/vision-node/include/pins.h, config.h
// Run:  node tools/wiring/gen-wiring.mjs
// Parts drawn in dashed boxes (regulators, drivers, battery...) are typical
// choices, not fixed by the code: see docs/WIRING.md.
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..", "..");
const OUT = join(ROOT, "docs", "wiring", "wiring-diagram.svg");

// ---- read the firmware ---------------------------------------------------------------
function defines(rel) {
  const src = readFileSync(join(ROOT, rel), "utf8");
  const map = new Map();
  for (const m of src.matchAll(/^#define\s+(\w+)\s+\(?\s*(-?(?:0x[0-9A-Fa-f]+|\d+))\s*\)?/gm)) {
    map.set(m[1], Number(m[2]));
  }
  return (name) => {
    if (!map.has(name)) throw new Error(`${rel}: #define ${name} not found`);
    return map.get(name);
  };
}
function constant(rel, name) {
  const m = readFileSync(join(ROOT, rel), "utf8").match(new RegExp(`\\b${name}\\s*=\\s*([0-9.]+)`));
  if (!m) throw new Error(`${rel}: ${name} not found`);
  return Number(m[1]);
}
const M = defines("firmware/main-controller/include/pins.h");
const V = defines("firmware/vision-node/include/pins.h");
const SHUNT = constant("firmware/main-controller/include/config.h", "kShuntOhms");
const LINK_BAUD = constant("firmware/main-controller/include/config.h", "kLinkBaud");
const LINK_BAUD_S3 = constant("firmware/vision-node/include/config.h", "kLinkBaud");
const MODEM_BAUD = constant("firmware/vision-node/include/config.h", "kModemBaud");
const LOCK_CAP_S = constant("firmware/main-controller/include/config.h", "kSolenoidHardCapMs") / 1000;
const LED_WARMUP_MS = constant("firmware/vision-node/include/config.h", "kLedWarmupMs");
if (LINK_BAUD !== LINK_BAUD_S3) throw new Error("kLinkBaud differs between the two boards");
const hex = (n) => "0x" + n.toString(16).toUpperCase().padStart(2, "0");
const g = (n) => `GPIO${n}`;

// ---- drawing helpers -----------------------------------------------------------------
const C = {
  v12: "#d9480f", v5: "#e03131", v5s: "#a61e4d", v3: "#f08c00", gnd: "#212529",
  sda: "#1c7ed6", scl: "#2b8a3e", spi: "#7048e8", uart: "#c2255c", modem: "#5c940d",
  pwm: "#b08900", sig: "#364fc7", echo: "#1098ad", drv: "#495057",
};
const FONT = "Segoe UI, Arial, Helvetica, sans-serif";
const parts = [];
const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
const add = (s) => parts.push(s);

function text(x, y, s, o = {}) {
  add(`<text x="${x}" y="${y}" font-size="${o.size ?? 13}" font-weight="${o.weight ?? 400}"` +
    ` text-anchor="${o.anchor ?? "start"}" fill="${o.fill ?? "#212529"}"` +
    (o.italic ? ` font-style="italic"` : "") + `>${esc(s)}</text>`);
}
function box(x, y, w, h, o = {}) {
  add(`<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${o.rx ?? 8}" fill="${o.fill ?? "#ffffff"}"` +
    ` stroke="${o.stroke ?? "#343a40"}" stroke-width="${o.sw ?? 1.6}"` +
    (o.dash ? ` stroke-dasharray="7 5"` : "") + `/>`);
}
function wire(pts, color, w = 2.6) {
  add(`<polyline points="${pts.map((p) => p.join(",")).join(" ")}" fill="none" stroke="${color}"` +
    ` stroke-width="${w}" stroke-linejoin="round" stroke-linecap="round"/>`);
}
const dot = (x, y, color) => add(`<circle cx="${x}" cy="${y}" r="4.5" fill="${color}"/>`);
function pinMark(x, y) {
  add(`<rect x="${x - 4}" y="${y - 4}" width="8" height="8" fill="#343a40"/>`);
}
function gnd(x, y) {
  wire([[x, y], [x, y + 10]], C.gnd, 2);
  add(`<path d="M${x - 11} ${y + 10}h22M${x - 7} ${y + 15}h14M${x - 3} ${y + 20}h6" stroke="${C.gnd}" stroke-width="2"/>`);
}
// Flag-shaped net label; anchor "end" points left (label sits left of x).
function net(x, y, name, color, anchor = "start") {
  const w = name.length * 7.4 + 16;
  const x0 = anchor === "start" ? x : x - w;
  add(`<rect x="${x0}" y="${y - 11}" width="${w}" height="22" rx="11" fill="${color}" fill-opacity="0.12"` +
    ` stroke="${color}" stroke-width="1.4"/>`);
  text(x0 + w / 2, y + 4.5, name, { size: 12, weight: 600, anchor: "middle", fill: color });
}
function resH(x1, x2, y, label, color) {
  const mid = (x1 + x2) / 2;
  wire([[x1, y], [mid - 18, y]], color);
  wire([[mid + 18, y], [x2, y]], color);
  add(`<rect x="${mid - 18}" y="${y - 7}" width="36" height="14" rx="2" fill="#fff" stroke="#343a40" stroke-width="1.6"/>`);
  text(mid, y - 11, label, { size: 11.5, anchor: "middle", weight: 600 });
}
function resV(x, y1, y2, label, color, left = false) {
  const mid = (y1 + y2) / 2;
  wire([[x, y1], [x, mid - 15]], color);
  wire([[x, mid + 15], [x, y2]], color);
  add(`<rect x="${x - 7}" y="${mid - 15}" width="14" height="30" rx="2" fill="#fff" stroke="#343a40" stroke-width="1.6"/>`);
  text(left ? x - 11 : x + 11, mid + 4, label, { size: 11.5, weight: 600, anchor: left ? "end" : "start" });
}
// LED, current flowing left -> right (anode left, cathode right)
function led(x, y, color) {
  add(`<path d="M${x} ${y - 8}L${x + 14} ${y}L${x} ${y + 8}Z" fill="${color}" stroke="#343a40" stroke-width="1.3"/>` +
    `<path d="M${x + 14} ${y - 8}V${y + 8}" stroke="#343a40" stroke-width="2"/>`);
}
function section(x, y, w, h, title) {
  add(`<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="14" fill="#f8f9fa" stroke="#ced4da" stroke-width="1.2"/>`);
  text(x + 16, y + 26, title, { size: 15, weight: 700, fill: "#495057" });
}

// =========================================================================================
const W = 2780, H = 2200;

// ---- title -----------------------------------------------------------------------------
text(40, 52, "Smart Waste Bin: wiring diagram", { size: 30, weight: 700 });
text(40, 82,
  `Main controller (ESP32 DevKit V1) + vision node (ESP32-S3-CAM N16R8). Logic is 3.3 V unless marked. ` +
  `Pins drawn by function, not header order: find each GPIO by its silkscreen number.`, { size: 15, fill: "#495057" });
text(40, 104, "Solid boxes and every GPIO / address come from the firmware (pins.h). Dashed boxes are typical parts: confirm against your power design (docs/WIRING.md).",
  { size: 14, fill: "#868e96", italic: true });

section(20, 125, 2740, 1075, "MAIN CONTROLLER SIDE");
section(20, 1270, 1340, 880, "POWER (typical parts: confirm with your power design)");
section(1380, 1270, 1380, 690, "VISION NODE SIDE");

// ---- main controller board ---------------------------------------------------------------
const MX = 1150, MY = 170, MW = 300, MH = 980;
box(MX, MY, MW, MH, { fill: "#e7f5ff", stroke: "#1864ab", sw: 2.4, rx: 12 });
text(MX + MW / 2, MY + 26, "MAIN CONTROLLER", { size: 17, weight: 700, anchor: "middle", fill: "#1864ab" });
text(MX + MW / 2, MY + 46, "ESP32 DevKit V1 (38-pin)", { size: 13, anchor: "middle", fill: "#1864ab" });
const mainNotes = [
  "Spare GPIO: 15, 25, 26",
  `GPIO${M("PIN_BUZZER")} must be LOW at boot`,
  `GPIO${M("PIN_SOLENOID")} = onboard LED`,
];
mainNotes.forEach((s, i) => text(MX + 14, 703 + i * 18, s, { size: 12, fill: "#495057", italic: true }));

function mainLeft(y, label) { pinMark(MX, y); text(MX + 12, y + 4.5, label, { size: 12.5, weight: 600 }); }
function mainRight(y, label) { pinMark(MX + MW, y); text(MX + MW - 12, y + 4.5, label, { size: 12.5, weight: 600, anchor: "end" }); }

// --- RC522 (SPI) ---
const spi = [
  [240, M("PIN_RC522_SS"), "SDA (CS)", "CS"],
  [275, M("PIN_SPI_SCK"), "SCK", "SCK"],
  [310, M("PIN_SPI_MOSI"), "MOSI", "MOSI"],
  [345, M("PIN_SPI_MISO"), "MISO", "MISO"],
];
box(500, 200, 330, 235);
text(665, 405, "RC522 RFID reader (SPI)", { size: 14, weight: 700, anchor: "middle" });
text(665, 424, "3.3 V ONLY: never 5 V", { size: 12, anchor: "middle", fill: C.v5, weight: 600 });
for (const [y, gpio, rcName, fn] of spi) {
  mainLeft(y, `${g(gpio)}  SPI ${fn}`);
  wire([[MX, y], [830, y]], C.spi);
  pinMark(830, y);
  text(818, y + 4.5, rcName, { size: 12.5, anchor: "end", weight: 600 });
}
pinMark(830, 380); text(818, 384.5, "IRQ (not connected)", { size: 12, anchor: "end", fill: "#868e96" });
for (const [y, name] of [[250, "3.3V"], [290, "RST"]]) {
  pinMark(500, y); text(512, y + 4.5, name, { size: 12.5, weight: 600 });
  wire([[500, y], [470, y]], C.v3); net(470, y, "+3V3_MAIN", C.v3, "end");
}
pinMark(500, 330); text(512, 334.5, "GND", { size: 12.5, weight: 600 });
wire([[500, 330], [480, 330]], C.gnd); gnd(480, 330);

// --- I2C bus ---
const SDA_X = 1000, SCL_X = 1040;
const sdaY = 440, sclY = 475;
mainLeft(sdaY, `${g(M("PIN_I2C_SDA"))}  I2C SDA`);
mainLeft(sclY, `${g(M("PIN_I2C_SCL"))}  I2C SCL`);
wire([[MX, sdaY], [SDA_X, sdaY], [SDA_X, 1020]], C.sda);
wire([[MX, sclY], [SCL_X, sclY], [SCL_X, 1060]], C.scl);
dot(SDA_X, sdaY, C.sda); dot(SCL_X, sclY, C.scl);
text(SDA_X - 8, 500, "SDA", { size: 12, weight: 700, anchor: "end", fill: C.sda });
text(SCL_X + 8, 500, "SCL", { size: 12, weight: 700, fill: C.scl });
text(SCL_X + 8, 516, "I2C bus 3.3 V", { size: 11, fill: "#495057" });
text(SCL_X + 8, 531, "4.7 kΩ pull-ups", { size: 11, fill: "#495057" });
text(SCL_X + 8, 546, "(usually on modules)", { size: 11, fill: "#495057" });
function i2cTap(yS, yC, right = 830) {
  wire([[SDA_X, yS], [right, yS]], C.sda); dot(SDA_X, yS, C.sda); pinMark(right, yS);
  wire([[SCL_X, yC], [right, yC]], C.scl); dot(SCL_X, yC, C.scl); pinMark(right, yC);
  text(right - 12, yS + 4.5, "SDA", { size: 12.5, anchor: "end", weight: 600 });
  text(right - 12, yC + 4.5, "SCL", { size: 12.5, anchor: "end", weight: 600 });
}

// PCF8574 + LED panel
box(560, 510, 270, 255);
text(650, 535, `PCF8574 I/O expander`, { size: 14, weight: 700, anchor: "middle" });
text(650, 553, `addr ${hex(M("I2C_ADDR_PCF8574"))}: A0-A2 → GND`, { size: 12, anchor: "middle" });
text(650, 571, "VCC +3V3_MAIN, GND", { size: 12, anchor: "middle" });
text(650, 589, "(PCF8574A would be 0x38)", { size: 11, anchor: "middle", fill: "#868e96" });
i2cTap(620, 655);
const ledRows = [
  ["PCF_BIT_FULL_1", "FULL plastic", "#fa5252", "220 Ω"],
  ["PCF_BIT_FULL_2", "FULL paper", "#fa5252", "220 Ω"],
  ["PCF_BIT_FULL_3", "FULL metal", "#fa5252", "220 Ω"],
  ["PCF_BIT_FULL_4", "FULL unknown", "#fa5252", "220 Ω"],
  ["PCF_BIT_RGB_R", "RGB red", "#fa5252", "220 Ω"],
  ["PCF_BIT_RGB_G", "RGB green", "#40c057", "47 Ω"],
  ["PCF_BIT_RGB_B", "RGB blue", "#4c6ef5", "47 Ω"],
];
ledRows.forEach(([bit, label, col, r], i) => {
  const y = 600 + i * 20 + (i >= 4 ? 4 : 0);
  const p = M(bit);
  pinMark(560, y); text(570, y + 4.5, `P${p}`, { size: 11.5, weight: 600 });
  wire([[560, y], [440, y]], C.drv, 1.8);
  led(426, y, col);
  wire([[426, y], [410, y]], C.v3, 1.8);
  add(`<rect x="372" y="${y - 5}" width="38" height="10" rx="2" fill="#fff" stroke="#343a40" stroke-width="1.3"/>`);
  text(391, y + 4, r, { size: 9.5, anchor: "middle" });
  wire([[372, y], [352, y]], C.v3, 1.8);
  text(346, y + 4.5, `${label}`, { size: 12, anchor: "end" });
});
text(352, 586, "anode side", { size: 11, anchor: "end", fill: C.v3 });
add(`<path d="M352 600V748" stroke="${C.v3}" stroke-width="1.8"/>`);
wire([[352, 748], [352, 762]], C.v3, 1.8); net(352, 774, "+3V3_MAIN", C.v3, "end");
text(40, 600, "LED panel (active-LOW:", { size: 12, weight: 600, fill: "#495057" });
text(40, 616, "PCF pin sinks current)", { size: 12, weight: 600, fill: "#495057" });
text(40, 640, "RGB: common anode", { size: 12, fill: "#495057" });
text(40, 656, "to +3V3_MAIN", { size: 12, fill: "#495057" });
pinMark(560, 750); text(570, 754.5, `P${M("PCF_BIT_SPARE")} spare`, { size: 11.5, fill: "#868e96" });

// INA226 x2
box(560, 790, 270, 85);
text(575, 812, `INA226 #1 LOAD  addr ${hex(M("I2C_ADDR_INA_LOAD"))}`, { size: 13.5, weight: 700 });
text(575, 831, "A0 → GND, A1 → GND, VCC +3V3_MAIN", { size: 11.5 });
text(575, 849, "IN+/IN−/VBUS: see POWER", { size: 11.5, fill: "#868e96" });
text(575, 866, "(battery voltage + load current)", { size: 11.5, fill: "#868e96" });
i2cTap(815, 845);
box(560, 890, 270, 85);
text(575, 912, `INA226 #2 SOLAR  addr ${hex(M("I2C_ADDR_INA_SOLAR"))}`, { size: 13.5, weight: 700 });
text(575, 931, "A0 → VS (+3V3), A1 → GND", { size: 11.5 });
text(575, 949, "IN+/IN−: see POWER", { size: 11.5, fill: "#868e96" });
text(575, 966, "(solar charge current)", { size: 11.5, fill: "#868e96" });
i2cTap(915, 945);

// BSS138 + LCD
box(660, 990, 170, 95, { dash: true });
text(745, 1010, "BSS138 level shifter", { size: 12.5, weight: 700, anchor: "middle" });
text(745, 1045, "LV +3V3_MAIN", { size: 11.5, anchor: "middle", fill: C.v3 });
text(745, 1063, "HV +5V_LOGIC", { size: 11.5, anchor: "middle", fill: C.v5 });
i2cTap(1020, 1060);
// HV side to LCD (labels LV1/LV2 implied by SDA/SCL)
for (const [y, col, nm] of [[1020, C.sda, "SDA"], [1060, C.scl, "SCL"]]) {
  pinMark(660, y); wire([[660, y], [600, y]], col); pinMark(600, y);
  text(588, y + 4.5, nm, { size: 12.5, anchor: "end", weight: 600 });
}
box(330, 990, 270, 95);
text(345, 1012, `LCD 20×4 + I2C backpack`, { size: 13.5, weight: 700 });
text(345, 1031, `addr ${hex(M("I2C_ADDR_LCD"))} (0x3F on some: edit pins.h)`, { size: 11.5 });
text(345, 1050, "VCC +5V_LOGIC, GND", { size: 11.5 });
text(345, 1069, "contrast pot on the backpack", { size: 11.5, fill: "#868e96" });

// --- HC-SR04 x4 with echo dividers ---
const usNames = ["Plastic", "Paper", "Metal", "Unknown"];
for (let i = 0; i < 4; i++) {
  const ty = 240 + i * 130, ey = ty + 40;
  const trig = M(`PIN_US_TRIG_${i + 1}`), echo = M(`PIN_US_ECHO_${i + 1}`);
  mainRight(ty, `TRIG${i + 1}  ${g(trig)}`);
  mainRight(ey, `ECHO${i + 1}  ${g(echo)} (input-only)`);
  wire([[MX + MW, ty], [1800, ty]], C.sig);
  wire([[MX + MW, ey], [1640, ey]], C.echo);
  dot(1640, ey, C.echo);
  resH(1640, 1800, ey, "1 kΩ", C.echo);
  resV(1640, ey, ey + 52, "2 kΩ", C.echo);
  gnd(1640, ey + 52);
  box(1800, ty - 25, 290, 90);
  pinMark(1800, ty); text(1812, ty + 4.5, "TRIG", { size: 12.5, weight: 600 });
  pinMark(1800, ey); text(1812, ey + 4.5, "ECHO (5 V)", { size: 12.5, weight: 600 });
  text(2078, ty - 4, `HC-SR04 #${i + 1}`, { size: 14, weight: 700, anchor: "end" });
  text(2078, ty + 14, `${usNames[i]} compartment`, { size: 12, anchor: "end" });
  text(2078, ey + 8, "VCC +5V_LOGIC, GND", { size: 11.5, anchor: "end", fill: C.v5 });
}
text(1655, 760 - 32, "Echo divider: 5 V → 3.33 V", { size: 11.5, fill: C.echo, weight: 600 });

// --- Servos ---
const servos = [
  [780, M("PIN_SERVO_MAIN"), "MG996R #1: tray (rotate)"],
  [870, M("PIN_SERVO_FLAP"), "MG996R #2: flap (tilt)"],
];
for (const [y, pin, label] of servos) {
  mainRight(y, `SERVO  ${g(pin)} (50 Hz PWM)`);
  wire([[MX + MW, y], [1800, y]], C.pwm);
  box(1800, y - 28, 290, 62);
  pinMark(1800, y); text(1812, y + 4.5, "SIG", { size: 12.5, weight: 600 });
  text(2078, y - 6, label, { size: 13, weight: 700, anchor: "end" });
  text(2078, y + 14, "V+ +5V_SERVO, GND", { size: 11.5, anchor: "end", fill: C.v5s });
}

// --- Solenoid driver ---
const solY = 970;
mainRight(solY, `LOCK  ${g(M("PIN_SOLENOID"))} (HIGH = open, ≤${LOCK_CAP_S} s)`);
wire([[MX + MW, solY], [1480, solY]], C.sig);
resH(1480, 1560, solY, "220 Ω", C.sig);
wire([[1560, solY], [1620, solY]], C.sig);
dot(1590, solY, C.sig); resV(1590, solY, solY + 48, "10 kΩ", C.sig, true); gnd(1590, solY + 48);
box(1620, 945, 150, 90, { dash: true });
text(1695, 1000, "N-MOSFET", { size: 12.5, weight: 700, anchor: "middle" });
text(1695, 1016, "logic-level", { size: 11, anchor: "middle" });
text(1695, 1030, "(IRLZ44N)", { size: 11, anchor: "middle", fill: "#868e96" });
pinMark(1620, solY); text(1630, solY + 4.5, "G", { size: 12, weight: 700 });
pinMark(1770, 975); text(1760, 979.5, "D", { size: 12, weight: 700, anchor: "end" });
wire([[1695, 1035], [1695, 1045]], C.gnd); gnd(1695, 1045);
text(1705, 1052, "S", { size: 12, weight: 700 });
wire([[1770, 975], [1800, 975]], C.v12);
box(1800, 940, 290, 90, { dash: true });
pinMark(1800, 975); text(1812, 979.5, "coil −", { size: 12.5, weight: 600 });
text(2078, 960, "Solenoid lock 12 V", { size: 13.5, weight: 700, anchor: "end" });
text(2078, 979, "coil + → +12V", { size: 11.5, anchor: "end", fill: C.v12 });
text(2078, 997, "flyback diode 1N5819 across", { size: 11.5, anchor: "end" });
text(2078, 1014, "coil, stripe (K) to +12V", { size: 11.5, anchor: "end" });

// --- Buzzer driver ---
const buzY = 1080;
mainRight(buzY, `BUZZER  ${g(M("PIN_BUZZER"))} (strap: LOW at boot)`);
wire([[MX + MW, buzY], [1500, buzY]], C.sig);
dot(1490, buzY, C.sig); resV(1490, buzY, buzY + 44, "10 kΩ", C.sig); gnd(1490, buzY + 44);
resH(1500, 1620, buzY, "1 kΩ", C.sig);
box(1620, 1058, 150, 80, { dash: true });
text(1695, 1108, "NPN S8050", { size: 12.5, weight: 700, anchor: "middle" });
text(1695, 1124, "(or 2N2222)", { size: 11, anchor: "middle", fill: "#868e96" });
pinMark(1620, buzY); text(1630, buzY + 4.5, "B", { size: 12, weight: 700 });
pinMark(1770, 1088); text(1760, 1092.5, "C", { size: 12, weight: 700, anchor: "end" });
wire([[1695, 1138], [1695, 1146]], C.gnd); gnd(1695, 1146);
text(1705, 1153, "E", { size: 12, weight: 700 });
wire([[1770, 1088], [1800, 1088]], C.v5);
box(1800, 1055, 290, 70, { dash: true });
pinMark(1800, 1088); text(1812, 1092.5, "−", { size: 14, weight: 700 });
text(2078, 1077, "Active buzzer 5 V", { size: 13.5, weight: 700, anchor: "end" });
text(2078, 1096, "+ → +5V_LOGIC", { size: 11.5, anchor: "end", fill: C.v5 });
text(2078, 1114, "(no tone generation)", { size: 11.5, anchor: "end", fill: "#868e96" });

// --- spare notes on the far right ---
text(2140, 245, "Driver notes", { size: 14, weight: 700 });
[
  "• ECHO pins 34/35/36/39 are input-only:",
  "  always through the 1 kΩ / 2 kΩ divider.",
  "• Servo signal straight from the GPIO;",
  "  servo power from its own buck.",
  "• 10 kΩ on GPIO12 keeps the flash-",
  "  voltage strap LOW at reset.",
  "• 10 kΩ gate pull-down keeps the lock",
  "  shut while the ESP32 boots.",
  `• Firmware caps the lock at ${LOCK_CAP_S} s.`,
].forEach((s, i) => text(2140, 270 + i * 19, s, { size: 12, fill: "#495057" }));

// --- main board power + UART pins (bottom) ---
const MB = MY + MH;
const bottom = [
  [1185, "VIN", "+5V_LOGIC", C.v5], [1235, "GND", null, C.gnd], [1285, "3V3", "+3V3_MAIN", C.v3],
];
for (const [x, nm, netName, col] of bottom) {
  pinMark(x, MB); text(x, MB - 10, nm, { size: 11.5, weight: 600, anchor: "middle" });
  if (netName) {
    wire([[x, MB], [x, MB + 22]], col);
    add(`<g transform="rotate(90 ${x} ${MB + 22})">`);
    net(x, MB + 22, netName, col);
    add(`</g>`);
  } else { gnd(x, MB); }
}
const tx = M("PIN_LINK_TX"), rx = M("PIN_LINK_RX");
pinMark(1360, MB); text(1360, MB - 10, `TX ${tx}`, { size: 11.5, weight: 600, anchor: "middle" });
pinMark(1415, MB); text(1415, MB - 10, `RX ${rx}`, { size: 11.5, weight: 600, anchor: "middle" });

// ---- vision node board -----------------------------------------------------------------
const SX = 1500, SY = 1320, SW = 300, SH = 530;
box(SX, SY, SW, SH, { fill: "#fff4e6", stroke: "#d9480f", sw: 2.4, rx: 12 });
text(SX + SW / 2, SY + 70, "VISION NODE", { size: 17, weight: 700, anchor: "middle", fill: "#d9480f" });
text(SX + SW / 2, SY + 90, "ESP32-S3-CAM N16R8", { size: 13, anchor: "middle", fill: "#d9480f" });
const onboard = [
  "On the board (no wiring):",
  "• Camera, ESP32S3_EYE pins:",
  `  XCLK ${V("XCLK_GPIO_NUM")}, SIOD ${V("SIOD_GPIO_NUM")}, SIOC ${V("SIOC_GPIO_NUM")}`,
  `  PCLK ${V("PCLK_GPIO_NUM")}, VSYNC ${V("VSYNC_GPIO_NUM")}, HREF ${V("HREF_GPIO_NUM")}`,
  `  Y2-Y9: ${[2, 3, 4, 5, 6, 7, 8, 9].map((n) => V(`Y${n}_GPIO_NUM`)).join(" ")}`,
  "• microSD (SD_MMC 1-bit):",
  `  CMD ${V("PIN_SD_CMD")}, CLK ${V("PIN_SD_CLK")}, D0 ${V("PIN_SD_D0")}`,
  `• Status RGB LED: GPIO${V("PIN_STATUS_RGB")}`,
  "• USB-C: power + console",
  "",
  "Never use: 0, 3, 19, 20,",
  "35-37, 43-46 (strap/USB/PSRAM)",
  "",
  "* = CHECK ON BOARD pin:",
  "  verify with bench_pins.",
];
onboard.forEach((s, i) => text(SX + 16, SY + 128 + i * 19, s, { size: 12, fill: i === 0 ? "#212529" : "#495057", weight: i === 0 ? 700 : 400 }));

// UART link main <-> S3 (top edge of S3)
const s3rx = V("PIN_LINK_RX"), s3tx = V("PIN_LINK_TX");
pinMark(1560, SY); text(1560, SY + 22, `RX ${s3rx}*`, { size: 11.5, weight: 600, anchor: "middle" });
pinMark(1640, SY); text(1640, SY + 22, `TX ${s3tx}*`, { size: 11.5, weight: 600, anchor: "middle" });
wire([[1360, MB], [1360, 1244], [1560, 1244], [1560, SY]], C.uart);
wire([[1415, MB], [1415, 1222], [1640, 1222], [1640, SY]], C.uart);
text(1470, 1214, `main TX ${tx} → S3 RX ${s3rx}`, { size: 12, weight: 600, fill: C.uart });
text(1658, 1262, `S3 TX ${s3tx} → main RX ${rx}`, { size: 12, weight: 600, fill: C.uart });
text(1658, 1290, `UART1, ${LINK_BAUD} 8N1, 3.3 V, common GND`, { size: 11.5, fill: C.uart });
// S3 power pins (bottom)
const SB = SY + SH;
for (const [x, nm, netName, col] of [[1560, "5V", "+5V_LOGIC", C.v5], [1620, "GND", null, C.gnd], [1680, "3V3", "+3V3_S3", C.v3]]) {
  pinMark(x, SB); text(x, SB - 10, nm, { size: 11.5, weight: 600, anchor: "middle" });
  if (netName) {
    wire([[x, SB], [x, SB + 20]], col);
    add(`<g transform="rotate(90 ${x} ${SB + 20})">`); net(x, SB + 20, netName, col); add(`</g>`);
  } else { gnd(x, SB); }
}

function s3Right(y, label, fn) {
  pinMark(SX + SW, y); text(SX + SW - 12, y + 4.5, label, { size: 12.5, weight: 600, anchor: "end" });
  if (fn) text(SX + SW + 14, y - 8, fn, { size: 11.5, weight: 600, fill: "#495057" });
}

// IR sensor
const irY = 1380;
s3Right(irY, `${g(V("PIN_IR_ITEM"))}*`, "IR item sensor");
wire([[SX + SW, irY], [2150, irY]], C.sig);
box(2150, irY - 35, 330, 82, { dash: true });
pinMark(2150, irY); text(2162, irY + 4.5, "OUT", { size: 12.5, weight: 600 });
text(2468, irY - 14, "IR item sensor (chamber)", { size: 13.5, weight: 700, anchor: "end" });
text(2468, irY + 5, "VCC +3V3_S3, GND", { size: 11.5, anchor: "end", fill: C.v3 });
text(2468, irY + 23, "OUT active LOW (internal pull-up, falling edge)", { size: 11, anchor: "end" });
text(2468, irY + 40, "5 V sensor? add a 1 k/2 k divider on OUT", { size: 11, anchor: "end", fill: "#868e96" });

// Inductive via PC817
const indY = 1500, indY2 = 1545;
s3Right(indY, `${g(V("PIN_INDUCTIVE"))}*`, "inductive");
wire([[SX + SW, indY], [1950, indY]], C.sig);
box(1950, 1470, 150, 105, { dash: true });
text(2025, 1560, "PC817", { size: 13, weight: 700, anchor: "middle" });
pinMark(1950, indY); text(1960, indY + 4.5, "4 C", { size: 11.5, weight: 600 });
pinMark(1950, indY2); text(1960, indY2 + 4.5, "3 E", { size: 11.5, weight: 600 });
pinMark(2100, indY); text(2090, indY + 4.5, "1 A", { size: 11.5, weight: 600, anchor: "end" });
pinMark(2100, indY2); text(2090, indY2 + 4.5, "2 K", { size: 11.5, weight: 600, anchor: "end" });
wire([[1950, indY2], [1915, indY2], [1915, indY2 + 10]], C.gnd); gnd(1915, indY2 + 10);
resH(2100, 2215, indY, "1.2 kΩ", C.v12);
wire([[2215, indY], [2228, indY]], C.v12); net(2228, indY, "+12V", C.v12);
wire([[2100, indY2], [2330, indY2]], C.gnd);
text(2215, indY2 - 6, "BLK (OUT)", { size: 11, anchor: "middle", fill: "#495057" });
box(2330, 1515, 340, 82, { dash: true });
pinMark(2330, indY2); text(2342, indY2 + 4.5, "BLK", { size: 12.5, weight: 600 });
text(2658, 1535, "Inductive sensor, NPN NO", { size: 13.5, weight: 700, anchor: "end" });
text(2658, 1554, "(e.g. LJ12A3-4-Z/BX, 6-36 V)", { size: 11.5, anchor: "end", fill: "#868e96" });
text(2658, 1572, "BRN +12V, BLU GND", { size: 11.5, anchor: "end", fill: C.v12 });
text(2658, 1590, "metal → BLK low → PC817 on → GPIO LOW", { size: 11, anchor: "end" });
text(1814, 1520, "INPUT_PULLUP,", { size: 10.5, fill: "#868e96" });
text(1814, 1533, "LOW = metal", { size: 10.5, fill: "#868e96" });

// Chamber LED driver
const ledY = 1640;
s3Right(ledY, `${g(V("PIN_CHAMBER_LED"))}*`);
wire([[SX + SW, ledY], [1840, ledY]], C.sig);
resH(1840, 1920, ledY, "220 Ω", C.sig);
text(1814, ledY + 22, "chamber LED", { size: 11.5, weight: 600, fill: "#495057" });
dot(1940, ledY, C.sig); wire([[1920, ledY], [1960, ledY]], C.sig);
resV(1940, ledY, ledY + 46, "10 kΩ", C.sig, true); gnd(1940, ledY + 46);
box(1960, 1615, 140, 85, { dash: true });
text(2030, 1670, "N-MOSFET", { size: 12.5, weight: 700, anchor: "middle" });
text(2030, 1686, "logic-level", { size: 11, anchor: "middle" });
pinMark(1960, ledY); text(1970, ledY + 4.5, "G", { size: 12, weight: 700 });
pinMark(2100, 1650); text(2090, 1654.5, "D", { size: 12, weight: 700, anchor: "end" });
wire([[2030, 1700], [2030, 1706]], C.gnd); gnd(2030, 1706);
wire([[2100, 1650], [2150, 1650]], C.v12);
box(2150, 1615, 330, 72, { dash: true });
pinMark(2150, 1650); text(2162, 1654.5, "−", { size: 14, weight: 700 });
text(2468, 1638, "Chamber LED (white, 12 V module)", { size: 13, weight: 700, anchor: "end" });
text(2468, 1657, "+ → +12V", { size: 11.5, anchor: "end", fill: C.v12 });
text(2468, 1675, `on ~${LED_WARMUP_MS} ms before each capture`, { size: 11, anchor: "end", fill: "#868e96" });

// A7670E modem
const mTx = 1780, mRx = 1820;
s3Right(mTx, `${g(V("PIN_MODEM_TX"))}* TX`);
s3Right(mRx, `${g(V("PIN_MODEM_RX"))}* RX`);
wire([[SX + SW, mTx], [2150, mTx]], C.modem);
wire([[SX + SW, mRx], [2150, mRx]], C.modem);
text(1975, mTx - 8, `modem UART2, ${MODEM_BAUD} 8N1`, { size: 11.5, anchor: "middle", fill: C.modem, weight: 600 });
box(2150, 1740, 380, 165, { dash: true });
pinMark(2150, mTx); text(2162, mTx + 4.5, "RXD", { size: 12.5, weight: 600 });
pinMark(2150, mRx); text(2162, mRx + 4.5, "TXD", { size: 12.5, weight: 600 });
text(2518, 1762, "SIMCOM A7670E 4G LTE board", { size: 13.5, weight: 700, anchor: "end" });
text(2518, 1781, "UART at 3.3 V logic, auto power-on", { size: 11.5, anchor: "end" });
text(2518, 1800, "PWRKEY: not connected", { size: 11.5, anchor: "end" });
text(2518, 1819, "VIN +5V_LOGIC, GND", { size: 11.5, anchor: "end", fill: C.v5 });
text(2518, 1838, "2 A peaks: short thick wires,", { size: 11.5, anchor: "end" });
text(2518, 1857, "1000 µF at the module", { size: 11.5, anchor: "end" });
text(2518, 1876, "LTE antenna + nano-SIM", { size: 11.5, anchor: "end" });
text(2518, 1895, "(Smart/TNT, APN internet)", { size: 11.5, anchor: "end", fill: "#868e96" });

// ---- power ---------------------------------------------------------------------------------
// Solar panel
box(50, 1330, 210, 110, { dash: true });
text(65, 1354, "Solar panel", { size: 14, weight: 700 });
text(65, 1373, "12 V nominal", { size: 12 });
text(65, 1391, "Voc must stay < 36 V", { size: 11.5, fill: "#868e96" });
text(65, 1408, "(INA226 limit)", { size: 11.5, fill: "#868e96" });
pinMark(260, 1360); text(250, 1364.5, "+", { size: 15, weight: 700, anchor: "end" });
pinMark(260, 1425); text(250, 1429.5, "−", { size: 15, weight: 700, anchor: "end" });
// INA226 #2 shunt
wire([[260, 1360], [330, 1360]], C.v12);
box(330, 1330, 210, 62);
text(435, 1351, `INA226 #2 shunt ${SHUNT} Ω`, { size: 12.5, weight: 700, anchor: "middle" });
text(435, 1368, `(addr ${hex(M("I2C_ADDR_INA_SOLAR"))}) solar current`, { size: 11.5, anchor: "middle" });
text(435, 1384, "IN+ panel side → IN− controller", { size: 10.5, anchor: "middle", fill: "#868e96" });
pinMark(330, 1360); pinMark(540, 1360);
wire([[540, 1360], [620, 1360]], C.v12);
wire([[260, 1425], [620, 1425]], C.gnd);
// Charge controller
box(620, 1325, 250, 130, { dash: true });
text(745, 1347, "Solar charge controller", { size: 13.5, weight: 700, anchor: "middle" });
text(745, 1365, "12 V, PWM or MPPT", { size: 11.5, anchor: "middle" });
text(745, 1382, "COMMON-NEGATIVE type", { size: 11.5, anchor: "middle", fill: C.v5, weight: 600 });
text(745, 1399, "(LOAD terminals unused)", { size: 11, anchor: "middle", fill: "#868e96" });
pinMark(620, 1360); text(630, 1364.5, "PV+", { size: 11.5, weight: 600 });
pinMark(620, 1425); text(630, 1429.5, "PV−", { size: 11.5, weight: 600 });
pinMark(680, 1455); text(680, 1446, "BAT−", { size: 11, weight: 600, anchor: "middle" });
pinMark(800, 1455); text(800, 1446, "BAT+", { size: 11, weight: 600, anchor: "middle" });
// Battery
wire([[680, 1455], [680, 1530]], C.gnd);
wire([[800, 1455], [800, 1530]], C.v12);
dot(680, 1492, C.gnd); wire([[680, 1492], [600, 1492], [600, 1500]], C.gnd); gnd(600, 1500);
text(590, 1540, "GND star point", { size: 11.5, anchor: "end", weight: 600 });
text(590, 1556, "(battery −)", { size: 11.5, anchor: "end" });
box(620, 1530, 250, 95, { dash: true });
pinMark(680, 1530); text(680, 1550, "−", { size: 15, weight: 700, anchor: "middle" });
pinMark(800, 1530); text(800, 1550, "+", { size: 15, weight: 700, anchor: "middle" });
text(745, 1575, "12 V battery", { size: 14, weight: 700, anchor: "middle" });
text(745, 1593, "low 12.3 V / critical 11.6 V", { size: 11.5, anchor: "middle" });
text(745, 1610, "(admin Settings)", { size: 11, anchor: "middle", fill: "#868e96" });
// Fuse + INA226 #1
dot(800, 1492, C.v12);
wire([[800, 1492], [905, 1492]], C.v12);
box(905, 1478, 90, 28, { dash: true, rx: 14 });
text(950, 1497, "FUSE", { size: 11.5, weight: 700, anchor: "middle" });
text(950, 1470, "e.g. 10 A", { size: 11, anchor: "middle", fill: "#868e96" });
wire([[995, 1492], [1040, 1492]], C.v12);
box(1040, 1455, 220, 75);
text(1150, 1476, `INA226 #1 shunt ${SHUNT} Ω`, { size: 12.5, weight: 700, anchor: "middle" });
text(1150, 1493, `(addr ${hex(M("I2C_ADDR_INA_LOAD"))}) load current`, { size: 11.5, anchor: "middle" });
text(1150, 1509, "VBUS → IN+ (battery side)", { size: 11, anchor: "middle", fill: C.v12, weight: 600 });
text(1150, 1524, "= battery voltage", { size: 10.5, anchor: "middle", fill: "#868e96" });
pinMark(1040, 1492); pinMark(1260, 1492);
wire([[1260, 1492], [1310, 1492], [1310, 1700]], C.v12);
// 12 V load bus
wire([[1310, 1700], [150, 1700]], C.v12, 4);
text(1290, 1690, "+12V LOAD BUS", { size: 13, weight: 700, anchor: "end", fill: C.v12 });
for (const x of [250, 590, 1040]) { dot(x, 1700, C.v12); wire([[x, 1700], [x, 1745]], C.v12); }
box(120, 1745, 260, 105, { dash: true });
text(250, 1768, "Buck A 12 → 5-6 V, ≥ 5 A", { size: 12.5, weight: 700, anchor: "middle" });
text(250, 1787, "servos only", { size: 11.5, anchor: "middle" });
text(250, 1805, "1000 µF at the servo plugs", { size: 11.5, anchor: "middle" });
wire([[250, 1850], [250, 1868]], C.v5s); net(250, 1880, "+5V_SERVO", C.v5s);
box(460, 1745, 260, 105, { dash: true });
text(590, 1768, "Buck B 12 → 5 V, ≥ 3 A", { size: 12.5, weight: 700, anchor: "middle" });
text(590, 1787, "logic, sensors, modem", { size: 11.5, anchor: "middle" });
text(590, 1805, "470-1000 µF output", { size: 11.5, anchor: "middle" });
wire([[590, 1850], [590, 1868]], C.v5); net(590, 1880, "+5V_LOGIC", C.v5);
box(800, 1745, 480, 105, { dash: true });
text(1040, 1768, "+12V loads (straight from the bus)", { size: 12.5, weight: 700, anchor: "middle" });
text(1040, 1787, "solenoid coil +, chamber LED +,", { size: 11.5, anchor: "middle" });
text(1040, 1805, "inductive sensor BRN, PC817 1.2 kΩ", { size: 11.5, anchor: "middle" });
text(1040, 1823, "fuse each branch as your design requires", { size: 11, anchor: "middle", fill: "#868e96" });

const rails = [
  ["+12V", C.v12, "solenoid lock, chamber LED, inductive sensor (BRN), PC817 LED resistor"],
  ["+5V_SERVO", C.v5s, "MG996R #1 and #2 V+ (never from the ESP32 5 V pin)"],
  ["+5V_LOGIC", C.v5, "ESP32 VIN, S3-CAM 5V, A7670E VIN, HC-SR04 ×4, LCD, BSS138 HV, buzzer +"],
  ["+3V3_MAIN", C.v3, "from the ESP32 3V3 pin: RC522, INA226 ×2, PCF8574 + LED anodes, BSS138 LV"],
  ["+3V3_S3", C.v3, "from the S3-CAM 3V3 pin: IR sensor"],
  ["GND", C.gnd, "ONE common ground: battery −, controller, both bucks, both boards, modem, all modules"],
];
rails.forEach(([nm, col, desc], i) => {
  const y = 1935 + i * 34;
  net(60, y, nm, col);
  text(200, y + 4.5, desc, { size: 12.5 });
});

// ---- legend --------------------------------------------------------------------------------
box(1380, 1965, 1380, 215, { fill: "#ffffff", stroke: "#ced4da" });
text(1400, 1991, "Legend", { size: 15, weight: 700 });
const legend = [
  [C.v12, "+12 V"], [C.v5, "+5 V logic"], [C.v5s, "+5 V servo"], [C.v3, "+3.3 V"], [C.gnd, "GND"],
  [C.sda, "I2C SDA"], [C.scl, "I2C SCL"], [C.spi, "SPI"], [C.uart, "UART1 board link"], [C.modem, "UART2 modem"],
  [C.pwm, "servo PWM"], [C.sig, "digital signal"], [C.echo, "ultrasonic echo"],
];
legend.forEach(([col, nm], i) => {
  const x = 1400 + (i % 5) * 260, y = 2017 + Math.floor(i / 5) * 26;
  wire([[x, y], [x + 40, y]], col, 4);
  text(x + 50, y + 4.5, nm, { size: 12.5 });
});
add(`<rect x="1400" y="2091" width="40" height="18" rx="4" fill="#fff" stroke="#343a40" stroke-width="1.6"/>`);
text(1450, 2105, "from the firmware (exact)", { size: 12.5 });
add(`<rect x="1660" y="2091" width="40" height="18" rx="4" fill="#fff" stroke="#343a40" stroke-width="1.6" stroke-dasharray="7 5"/>`);
text(1710, 2105, "typical part / value: confirm", { size: 12.5 });
dot(1975, 2100, "#343a40"); text(1987, 2105, "joined wires (crossing without a dot = not joined)", { size: 12.5 });
text(1400, 2137, `Generated from firmware/*/include/pins.h and config.h by tools/wiring/gen-wiring.mjs. ` +
  `Do not edit the SVG by hand: change pins.h, then re-run the generator.`, { size: 12, fill: "#868e96", italic: true });
text(1400, 2159, "* = vision-node pin marked CHECK ON BOARD in pins.h (verify with the bench_pins sketch before soldering).",
  { size: 12, fill: "#868e96", italic: true });

// ---- write -----------------------------------------------------------------------------------
const svg = `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}" font-family="${FONT}">
<rect width="${W}" height="${H}" fill="#ffffff"/>
${parts.join("\n")}
</svg>
`;
mkdirSync(dirname(OUT), { recursive: true });
writeFileSync(OUT, svg);
console.log(`wrote ${OUT} (${(svg.length / 1024).toFixed(0)} KB)`);
