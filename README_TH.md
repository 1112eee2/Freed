# Freed V3.1 — บอทหมากฮอสไทยโอเพนซอร์ส (คู่มือภาษาไทย)

> 🌐 **Language:** **🇹🇭 ภาษาไทย (หน้านี้)** | [🇺🇸 English (README.md)](README.md)

**Freed V3.1 (`v3.1.0`)** คือบอท/เอนจิ้นหมากฮอสไทยโอเพนซอร์สฟรี ภาษา C17 แท้ 100% ที่เล่นตามกติกาหมากฮอสไทยครบถ้วน (บังคับกิน กินต่อหลายทอด ฮอสเดินยาวหยุดหลังตัวที่ถูกกิน และเข้าฮอสจบตา) ใช้โครงข่ายประสาท **MKNNUE9** รุ่นใหม่ที่ **ฝังอยู่ในตัวไฟล์โปรแกรม `freed` / `freed.exe` เลยในไฟล์เดียว** (ย้ายเฉพาะ `freed.exe` ไปวางใน GUI ไหนก็เล่นได้ทันที ไม่ต้องห่วงไฟล์ `model.mknnue` หาย) รองรับทั้ง Windows (x64/ARM64), macOS (Apple Silicon) และ Linux (x64/ARM64) โดยไม่ต้องติดตั้ง Python

### ไฮไลต์ความแรง `Freed V3.1.0` เทียบกับ `Freed V3.0.0` (วัดจริง `8,800` เกม, ปิดตำราเปิด)
- **ปิดจุดอ่อนเอนเกมไร้ Tablebase (`project`, `800` เกม):** ชนะ V3.0.0 ขาดลอย **`+40.13 ± 10.24 Elo`** (`+95.23 nElo`, ชนะคู่ชี้ขาด **`79.87%`**, เร็วขึ้น `+21.3%`) จากหัว Bucket-0 (`2–6` ตัว) ที่เทรนเอนเกมจริง `600,000` ตำแหน่ง + clock hydration
- **เกมเร็ว Ultra-Short Blitz (`1T 1s+0.05s`, TB2–6, `3,000` เกม):** **`+24.24 Elo`** (ตัด forfeit **`+25.62 ± 4.35 Elo`**, `0` คู่ `LL`)
- **เกมมาตรฐาน 1 เธรด (`1T 6s+0.06s`, TB2–6, `3,000` เกม):** **`+21.80 Elo`** (ตัด forfeit **`+22.14 ± 3.58 Elo`**, `223 WD + 2 WW` vs `37 LD` = **`6.08×`**, **`0` คู่ `LL`**)
- **เกมหลายเธรด 12 เธรด (`12T 6s+0.06s`, TB2–6, `2,000` เกม):** **`+9.90 Elo`** (ตัด forfeit **`+9.93 ± 3.27 Elo`**, **`+46.30 ± 15.25 nElo`**, `76 WD : 19 LD` = **`4.00×`**, **`0` คู่ `LL`**)
- **ฟรี 100% เปิดซอร์สโค้ดทั้งหมด** ไม่มีโฆษณา ไม่เก็บข้อมูล

![วิวัฒนาการความแข็งแกร่ง Freed (v1.0 ถึง v3.1.0)](https://raw.githubusercontent.com/1112eee2/Freed/main/assets/elo_progression.gif)

---

## วิธีโหลดไปเล่นทันที (Windows — ชุดพร้อมเล่น ไม่ต้องลง Python)

1. เข้าหน้า **[Freed Releases (Latest)](https://github.com/1112eee2/Freed/releases/latest)** แล้วโหลดไฟล์ **`Freed-v3.1.0-PlayNow-win-x64.zip`** *(รวมกระดาน `MakhosArena v0.2.2` + บอท `Freed V3.1.0` พร้อมเน็ตฝังในไฟล์เดียว)*
2. **คลิกขวาแตกไฟล์ ZIP ทั้งโฟลเดอร์ก่อน** *(ห้ามดับเบิลคลิกเปิดจากในไฟล์ ZIP โดยตรง)*
3. ดับเบิลคลิก **`MakhosArena.exe`** แล้วเดินหมากดำเล่นกับ Freed V3.1.0 ได้เลย *(หากขึ้น Windows SmartScreen ให้กด `More info` → `Run anyway`)*

### คีย์ลัดที่ใช้บ่อยใน MakhosArena
- **สลับฝั่ง / โหมดเล่น 2 คน:** เมนู **`เกม (Game)`** หรือไอคอนรูปหุ่นยนต์บนแถบเครื่องมือ
- **ปรับความเก่ง / เวลาคิดของบอท:** กด **`Ctrl+L`** *(ค่าเริ่มต้น 1 วินาที/ตา)*
- **จัดการเอนจิ้น / ปรับ Threads & Hash:** **`F11`** | **เปลี่ยนสีกระดาน:** **`F7`**
- **ย้อนตาเดิน:** **`Ctrl+Backspace`** | **วิเคราะห์เกมสด:** **`Shift+F11`**

---

## สำหรับคนที่อยากได้เฉพาะไฟล์เอนจิ้น (ไฟล์เดียวจบ มี NNUE ฝังในตัวแล้ว)

โหลดจากหน้า **[Freed Releases (Latest)](https://github.com/1112eee2/Freed/releases/latest)** ตามระบบปฏิบัติการ — แตกไฟล์แล้วนำ `freed` / `freed.exe` ไปต่อกับ **[MakhosArena](https://github.com/1112eee2/MakhosArena)** หรือ GUI/เว็บที่รองรับ UCI ได้ทันที (ไม่ต้องวาง `model.mknnue` คู่กันแล้ว และถ้าวางทับโฟลเดอร์ V3.0.0 เก่าที่มี `model.mknnue` เก่าอยู่ เอนจิ้นจะใช้เน็ตฝังใหม่ให้อัตโนมัติไม่พัง):

- **Windows x64:** `Freed-v3.1.0-win-x64.zip` *(รวม 6 ชุดคำสั่ง CPU อัตโนมัติ, รองรับโฟลเดอร์ชื่อภาษาไทย)*
- **Windows ARM64:** `Freed-v3.1.0-win-arm64.zip` *(NEON + DotProd อัตโนมัติ)*
- **macOS Apple Silicon (M1–M4):** `Freed-v3.1.0-macos-arm64.tar.gz` *(NEON + DotProd อัตโนมัติ)*
- **Linux x64 (static):** `Freed-v3.1.0-linux-x64.tar.gz`
- **Linux ARM64 (static):** `Freed-v3.1.0-linux-arm64.tar.gz`

---

## สำหรับนักพัฒนา GUI / เว็บ / บอท

- เอนจิ้นพ่นและรับสัญกรณ์ตัวเลข `1–32` แบบหมากฮอสไทยแท้ๆ (`21-17`, `14x23`, `7x14x23`)
- อ่านสเปกการเชื่อมต่อ UCI, `info string`, กติกา และฟอร์แมตไฟล์ `MKNNUE9` / `.mkbook.gz` / `MKTBCL01` ครบจบในหน้าเดียวที่ **[docs/INTERFACE.md](docs/INTERFACE.md)**

## ลิงก์ที่เกี่ยวข้อง

- **ดาวน์โหลดเวอร์ชันล่าสุด:** [Freed Releases (Latest)](https://github.com/1112eee2/Freed/releases/latest)
- **โปรแกรมกระดานเดสก์ท็อป:** [MakhosArena](https://github.com/1112eee2/MakhosArena)
- **เอกสารเทคนิค / กติกา:** [README.md](README.md) | [docs/INTERFACE.md](docs/INTERFACE.md) | [CHANGELOG.md](CHANGELOG.md) | [RULESET.json](RULESET.json) | [GPL-3.0](LICENSE)
