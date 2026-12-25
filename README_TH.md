# Freed V3 — บอทหมากฮอสไทยโอเพนซอร์ส (คู่มือภาษาไทย)

> 🌐 **Language:** **🇹🇭 ภาษาไทย (หน้านี้)** | [🇺🇸 English (README.md)](README.md)

**Freed V3 (`v3.0.0`)** คือบอท/เอนจินหมากฮอสไทยโอเพนซอร์สฟรี ภาษา C17 แท้ 100% ที่เล่นตามกติกาหมากฮอสไทยครบถ้วน (บังคับกิน กินต่อหลายทอด ฮอสเดินยาวหยุดหลังตัวที่ถูกกิน และเข้าฮอสจบตา) ใช้โครงข่ายประสาท **MKNNUE9** และรองรับการรันหลายเธรดบน Windows, macOS (Apple Silicon) และ Linux โดยไม่ต้องติดตั้ง Python

- **แข็งแกร่งกว่า Freed V2 ราว `+100 nElo` ทั้งแบบมีและไม่มี Tablebase** (`+99.76 nElo` จาก `8,000` เกมบน TB2–6 และ `+105.0 nElo` จาก `1,000` เกมแบบไม่มี TB)
- **ไม่แพ้เลย `100/100` เกม** เมื่อทดสอบกับ **Future** (`hosbase.com`) ที่เวลา `15s+0.3s` *(ปิดตำราเปิด — และ `v3.0.0` เป็นเวอร์ชันสุดท้ายที่ใช้วัดผลกับ HosBase)*
- **ฟรี 100% เปิดซอร์สโค้ดทั้งหมด** ไม่มีโฆษณา ไม่เก็บข้อมูล

![วิวัฒนาการความแข็งแกร่ง Freed (v1.0 ถึง v3.0.0)](assets/elo_progression.gif)

---

## วิธีโหลดไปเล่นทันที (Windows — ไม่ต้องลง Python)

1. เข้าหน้า **[Freed v3.0.0 Releases](https://github.com/1112eee2/Freed/releases/tag/v3.0.0)** แล้วโหลดไฟล์ **`Freed-v3.0.0-PlayNow-win-x64.zip`** *(รวมกระดาน `MakhosArena` + บอท `Freed V3` พร้อมเล่นในไฟล์เดียว)*
2. **คลิกขวาแตกไฟล์ ZIP ทั้งโฟลเดอร์ก่อน** *(ห้ามเปิดจากในไฟล์ ZIP โดยตรง)*
3. ดับเบิลคลิก **`MakhosArena.exe`** แล้วเดินหมากดำเล่นกับ Freed V3 ได้เลย *(หากขึ้น Windows SmartScreen ให้กด `More info` → `Run anyway`)*

### คีย์ลัดที่ใช้บ่อยใน MakhosArena
- **สลับฝั่ง / โหมดเล่น 2 คน:** เมนู **`เกม (Game)`** หรือไอคอนรูปหุ่นยนต์บนแถบเครื่องมือ
- **ปรับความเก่ง / เวลาคิดของบอท:** กด **`Ctrl+L`** *(ค่าเริ่มต้น 1 วินาที/ตา)*
- **ย้อนตาเดิน:** **`Ctrl+Backspace`** | **วิเคราะห์เกมสด:** **`Shift+F11`**

---

## สำหรับคนที่อยากได้เฉพาะไฟล์เอนจิน (`freed` / `freed.exe`)

โหลดจากหน้า [Releases](https://github.com/1112eee2/Freed/releases/tag/v3.0.0) ตามระบบปฏิบัติการ (เก็บ `freed` และ `model.mknnue` ไว้โฟลเดอร์เดียวกัน เอนจินจะโหลดโมเดลให้อัตโนมัติ):
- **Windows x64:** `Freed-v3.0.0-win-x64.zip` *(รวม 6 ชุดคำสั่ง CPU อัตโนมัติ, รองรับโฟลเดอร์ชื่อภาษาไทย)*
- **macOS Apple Silicon (M1–M4):** `Freed-v3.0.0-macos-arm64.tar.gz` *(NEON + DotProd อัตโนมัติ)*
- **Linux x64:** `Freed-v3.0.0-linux-x64.tar.gz`

---

## ลิงก์ที่เกี่ยวข้อง

- **ดาวน์โหลดทั้งหมด:** [Freed v3.0.0 Releases](https://github.com/1112eee2/Freed/releases/tag/v3.0.0)
- **โปรแกรมกระดานเดสก์ท็อป:** [MakhosArena](https://github.com/1112eee2/MakhosArena)
- **เอกสารเทคนิค / กติกา:** [README.md](README.md) | [CHANGELOG.md](CHANGELOG.md) | [RULESET.json](RULESET.json) | [GPL-3.0](LICENSE)
