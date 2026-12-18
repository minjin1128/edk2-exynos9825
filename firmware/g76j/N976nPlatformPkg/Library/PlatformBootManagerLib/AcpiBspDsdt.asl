/* SPDX-License-Identifier: MIT
 * IRQ1 Full Windows DSDT. TIRQ reports the dual-route admission result.
 * GPI1 exclusively owns the pin registers and GSI45. TSP0 owns HSI10 and
 * GSI420. Both are visible only after admission for this boot.
 */
DefinitionBlock ("AcpiBspDsdt.aml", "DSDT", 2, "N976N ", "SEC76   ", 1)
{
    Scope (\_SB)
    {
        Device (CPU0)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
        }
        Device (CPU1)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 1)
            Name (_STA, 0xDC)
        }
        Device (CPU2)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 2)
            Name (_STA, 0xDD)
        }
        Device (CPU3)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 3)
            Name (_STA, 0xDE)
        }
        Device (CPU4)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 4)
            Method (_STA, 0, NotSerialized) { Return (\_SB.CPU3._STA) }
        }
        Device (CPU5)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 5)
            Method (_STA, 0, NotSerialized) { Return (\_SB.CPU3._STA) }
        }
        Device (CPU6)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 6)
            Method (_STA, 0, NotSerialized) { Return (\_SB.CPU3._STA) }
        }
        Device (M4OB)
        {
            Name (_HID, EisaId ("PNP0C14"))
            Name (_UID, 0x6401)
            Method (_STA, 0, NotSerialized) { Return (\_SB.CPU3._STA) }
            Name (_WDG, Buffer () { 0xF2,0x23,0x12,0x9A,0xAD,0xDE,0x28,0x4D,0x80,0x25,0x00,0x26,0x51,0x04,0xAA,0x36,0x4D,0x34,0x01,0x00,0x21,0x12,0x90,0x05,0x66,0xD5,0xD1,0x11,0xB2,0xF0,0x00,0xA0,0xC9,0x06,0x29,0x10,0x42,0x4D,0x01,0x00 })
            Method (WQBM, 1, NotSerialized) { Return (Buffer () { 0x46,0x4F,0x4D,0x42,0x01,0x00,0x00,0x00,0x55,0x02,0x00,0x00,0xC0,0x04,0x00,0x00,0x44,0x53,0x00,0x01,0x1A,0x7D,0xDA,0x54,0x18,0x45,0x82,0x00,0x01,0x06,0x18,0x42,0x20,0x02,0x00,0x89,0xC0,0x72,0x68,0x24,0x19,0x06,0x65,0x01,0xC4,0x10,0x72,0xC1,0xC4,0x04,0x88,0x80,0x90,0x57,0x01,0x36,0x05,0x98,0x04,0x51,0xFF,0xFE,0x10,0x25,0xC1,0xA1,0x84,0x40,0x48,0xA2,0x00,0xF3,0x02,0x74,0x0B,0x30,0x2C,0xC0,0xB6,0x00,0xD3,0x02,0x1C,0x43,0x52,0x69,0xE0,0x94,0xC0,0x52,0x20,0x24,0x54,0x80,0x72,0x01,0xBE,0x05,0x68,0x47,0x94,0x64,0x01,0x96,0x61,0x44,0xE0,0x51,0x44,0x36,0x1A,0x87,0xC6,0x0E,0xC3,0x32,0xC1,0x34,0x88,0xC3,0x28,0x1B,0x59,0x04,0x9E,0x50,0xA7,0x02,0xE4,0x0A,0x10,0x26,0x40,0x3C,0xAA,0x30,0x9A,0x83,0x22,0x70,0xA1,0x31,0x32,0x20,0xE4,0x59,0x80,0xF5,0x91,0x10,0x02,0xBB,0x87,0x94,0x41,0x01,0xC6,0x04,0x28,0x43,0x90,0x33,0x01,0x1A,0x31,0x64,0x6B,0x6C,0xB2,0x08,0x25,0x8C,0x28,0x47,0x10,0x23,0x52,0x71,0x28,0x82,0x38,0x87,0x28,0xAD,0xA1,0x08,0x24,0x8A,0xB5,0xC1,0x08,0x3B,0x4A,0xC4,0xA8,0x11,0xA2,0x07,0x6A,0x7F,0x10,0x44,0xA4,0x83,0x71,0xB3,0x48,0xA3,0x41,0x8D,0x35,0xC1,0xB1,0x7B,0xDC,0x27,0xDC,0xB9,0x00,0xE9,0x73,0x13,0xC8,0xD1,0x1D,0x5C,0x9D,0x83,0x26,0xC3,0x63,0x58,0x09,0xB2,0xEB,0x14,0x00,0xC1,0x35,0xA0,0xA6,0x7F,0xF0,0x4C,0x10,0x1C,0x6A,0x88,0x1E,0x75,0xB8,0x13,0x38,0x44,0x06,0xE8,0x39,0x1D,0x37,0xD6,0xE1,0x64,0x34,0xE8,0x52,0x05,0x98,0x3D,0x00,0x68,0x92,0x09,0x8E,0xC7,0xD0,0xA7,0x7B,0x3E,0x27,0x9C,0xC0,0xF2,0x07,0x81,0x1A,0x99,0xFF,0xFF,0xD0,0x1E,0xE3,0x69,0xC5,0x0C,0xF9,0x2C,0x70,0x58,0x4C,0x2C,0x84,0x14,0x40,0x68,0x3C,0xE0,0x57,0x7C,0x34,0x10,0xC2,0x9B,0x81,0xE7,0x6B,0x82,0x51,0x4E,0x10,0x72,0xB2,0x0A,0x8F,0x07,0x75,0x3D,0x38,0x68,0x0B,0x3F,0x23,0x20,0x84,0x1F,0x25,0xA8,0xA8,0x71,0xD3,0xA3,0x03,0x3F,0x35,0xB0,0x6B,0x41,0xDC,0x67,0x00,0x0F,0xE5,0x8C,0x7C,0xB6,0xF0,0xC8,0xE0,0x47,0x1D,0x19,0x4A,0xCC,0xA9,0x82,0x00,0x1E,0xF5,0xC1,0x1E,0xB5,0x67,0x73,0xB6,0x9E,0xD8,0x71,0xF9,0xC6,0x10,0x24,0xD4,0x91,0x1C,0x88,0x47,0xF1,0xA6,0x10,0xA2,0xE6,0xF1,0x11,0x84,0x18,0xBD,0x43,0x6B,0x12,0x91,0x0E,0xF2,0xAD,0x20,0x46,0xC0,0xA2,0x81,0x04,0xD2,0xE7,0xF8,0x84,0x11,0xD9,0x23,0x88,0x79,0xAC,0x3E,0x50,0x04,0x8A,0x73,0x1C,0x8F,0x0A,0x1E,0x87,0x4F,0x0B,0x1C,0xEB,0x04,0xCE,0xC3,0x23,0x38,0x9D,0xC3,0x60,0x30,0x41,0x22,0x1E,0xC2,0x41,0x44,0x7A,0xEE,0xF0,0x19,0xC3,0x48,0x0F,0x00,0x87,0xDF,0xEA,0x3D,0x42,0xB2,0x60,0x10,0x87,0x89,0x93,0xF0,0x0C,0xCE,0xC7,0x48,0xEC,0x34,0xF1,0xF0,0xC0,0xC6,0xCD,0xC7,0xE9,0xD3,0xC0,0x0B,0xC2,0xD3,0x81,0xBF,0x26,0x3E,0x15,0xC0,0xBF,0x71,0x78,0x10,0xC7,0xF5,0x7E,0xF1,0x90,0x91,0xC0,0xFF,0xFF,0x41,0x07,0xC6,0x1E,0x0B,0xEC,0x57,0x00,0x42,0xF0,0x37,0x91,0xB3,0x38,0xD1,0x08,0x09,0x9E,0x2E,0x1E,0x3E,0x7A,0x9B,0x8E,0xC0,0x4F,0xE1,0xBC,0xA2,0x9D,0xBC,0x6F,0x11,0x1E,0xB8,0xA7,0xFE,0xC0,0xA1,0x93,0x00,0x7A,0x04,0x1C,0xFC,0x04,0x22,0x9F,0xCD,0x11,0x1C,0x4F,0x94,0xE0,0x07,0xE4,0xA3,0x49,0x84,0xBA,0x20,0x84,0x6F,0x84,0x33,0x88,0x72,0xDC,0xAF,0x09,0x1E,0x23,0x27,0xB0,0x42,0x9B,0x3E,0x35,0x1A,0xB5,0x6A,0x50,0xA6,0x46,0x99,0x06,0xB5,0xFA,0x54,0x6A,0xCC,0xD8,0x58,0x1D,0xF0,0xAD,0x20,0x10,0xCB,0x7B,0x56,0x08,0xC4,0x41,0x29,0x04,0xE2,0xFF,0x3F }) }

            Name (MC04, 0x6D4A0401)
            Name (MC05, 0x6D4A0501)
            Name (MC06, 0x6D4A0601)
            OperationRegion (RM04, SystemMemory, MC04, 4)
            OperationRegion (RM05, SystemMemory, MC05, 4)
            OperationRegion (RM06, SystemMemory, MC06, 4)
            Field (RM04, DWordAcc, NoLock, Preserve) { OS04, 32 }
            Field (RM05, DWordAcc, NoLock, Preserve) { OS05, 32 }
            Field (RM06, DWordAcc, NoLock, Preserve) { OS06, 32 }
            Method (WQM4, 1, Serialized)
            {
                Local0 = Buffer (16) {}
                If ((Arg0 != Zero) || (\_SB.CPU3._STA != 15) ||
                    (MC04 == Zero) || (MC05 == Zero) || (MC06 == Zero)) { Return (Local0) }
                CreateDWordField (Local0, 0, VRSN)
                CreateDWordField (Local0, 4, SJ04)
                CreateDWordField (Local0, 8, SJ05)
                CreateDWordField (Local0, 12, SJ06)
                VRSN = One
                SJ04 = OS04
                SJ05 = OS05
                SJ06 = OS06
                Return (Local0)
            }
        }
        Name (TIRQ, 0x495251E0)
// Generated by gen_asl.py from the fixed N976N PCIe0 register layout.
Device (WFI0) {
 Name (_HID, "N97W0001")
 Name (_UID, Zero)
 Name (WENA, 0xD7)
 Name (WDAT, Buffer (64) {
  0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E, 0x9F,
  0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF,
  0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF,
  0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF,
 })
 Name (WJRN, Buffer (200) {
  0x55, 0x54, 0x57, 0x56, 0x51, 0x50, 0x53, 0x52, 0x5D, 0x5C, 0x5F, 0x5E, 0x59, 0x58, 0x5B, 0x5A,
  0x45, 0x44, 0x47, 0x46, 0x41, 0x40, 0x43, 0x42, 0x4D, 0x4C, 0x4F, 0x4E, 0x49, 0x48, 0x4B, 0x4A,
  0x75, 0x74, 0x77, 0x76, 0x71, 0x70, 0x73, 0x72, 0x7D, 0x7C, 0x7F, 0x7E, 0x79, 0x78, 0x7B, 0x7A,
  0x65, 0x64, 0x67, 0x66, 0x61, 0x60, 0x63, 0x62, 0x6D, 0x6C, 0x6F, 0x6E, 0x69, 0x68, 0x6B, 0x6A,
  0x15, 0x14, 0x17, 0x16, 0x11, 0x10, 0x13, 0x12, 0x1D, 0x1C, 0x1F, 0x1E, 0x19, 0x18, 0x1B, 0x1A,
  0x5, 0x4, 0x7, 0x6, 0x1, 0x0, 0x3, 0x2, 0xD, 0xC, 0xF, 0xE, 0x9, 0x8, 0xB, 0xA,
  0x35, 0x34, 0x37, 0x36, 0x31, 0x30, 0x33, 0x32, 0x3D, 0x3C, 0x3F, 0x3E, 0x39, 0x38, 0x3B, 0x3A,
  0x25, 0x24, 0x27, 0x26, 0x21, 0x20, 0x23, 0x22, 0x2D, 0x2C, 0x2F, 0x2E, 0x29, 0x28, 0x2B, 0x2A,
  0xD5, 0xD4, 0xD7, 0xD6, 0xD1, 0xD0, 0xD3, 0xD2, 0xDD, 0xDC, 0xDF, 0xDE, 0xD9, 0xD8, 0xDB, 0xDA,
  0xC5, 0xC4, 0xC7, 0xC6, 0xC1, 0xC0, 0xC3, 0xC2, 0xCD, 0xCC, 0xCF, 0xCE, 0xC9, 0xC8, 0xCB, 0xCA,
  0xF5, 0xF4, 0xF7, 0xF6, 0xF1, 0xF0, 0xF3, 0xF2, 0xFD, 0xFC, 0xFF, 0xFE, 0xF9, 0xF8, 0xFB, 0xFA,
  0xE5, 0xE4, 0xE7, 0xE6, 0xE1, 0xE0, 0xE3, 0xE2, 0xED, 0xEC, 0xEF, 0xEE, 0xE9, 0xE8, 0xEB, 0xEA,
  0x95, 0x94, 0x97, 0x96, 0x91, 0x90, 0x93, 0x92,
 })
 Name (WSTA, Zero)
 Name (WRSL, Zero)
 Name (WSTP, Zero)
 Name (WFID, Zero)
 Name (WCLS, Zero)
 Name (WSUB, Zero)
 Name (WFCM, Zero)
 Name (WLTS, Zero)
 Name (WLNK, Zero)
 Name (WCMD, Zero)
 OperationRegion (P000, SystemMemory, 0x13C40024, 4)
 Field (P000, DWordAcc, NoLock, Preserve) { X000, 32 }
 OperationRegion (P001, SystemMemory, 0x10430084, 4)
 Field (P001, DWordAcc, NoLock, Preserve) { X001, 32 }
 OperationRegion (P002, SystemMemory, 0x13C40028, 4)
 Field (P002, DWordAcc, NoLock, Preserve) { X002, 32 }
 OperationRegion (P003, SystemMemory, 0x13C4002C, 4)
 Field (P003, DWordAcc, NoLock, Preserve) { X003, 32 }
 OperationRegion (P004, SystemMemory, 0x10430088, 4)
 Field (P004, DWordAcc, NoLock, Preserve) { X004, 32 }
 OperationRegion (P005, SystemMemory, 0x1043008C, 4)
 Field (P005, DWordAcc, NoLock, Preserve) { X005, 32 }
 OperationRegion (P006, SystemMemory, 0x13C40020, 4)
 Field (P006, DWordAcc, NoLock, Preserve) { X006, 32 }
 OperationRegion (P007, SystemMemory, 0x10430080, 4)
 Field (P007, DWordAcc, NoLock, Preserve) { X007, 32 }
 OperationRegion (P008, SystemMemory, 0x13C02000, 4)
 Field (P008, DWordAcc, NoLock, Preserve) { X008, 32 }
 OperationRegion (P009, SystemMemory, 0x13C02030, 4)
 Field (P009, DWordAcc, NoLock, Preserve) { X009, 32 }
 OperationRegion (P00A, SystemMemory, 0x13C02034, 4)
 Field (P00A, DWordAcc, NoLock, Preserve) { X00A, 32 }
 OperationRegion (P00B, SystemMemory, 0x13C02038, 4)
 Field (P00B, DWordAcc, NoLock, Preserve) { X00B, 32 }
 OperationRegion (P00C, SystemMemory, 0x13C0203C, 4)
 Field (P00C, DWordAcc, NoLock, Preserve) { X00C, 32 }
 OperationRegion (P00D, SystemMemory, 0x13C02040, 4)
 Field (P00D, DWordAcc, NoLock, Preserve) { X00D, 32 }
 OperationRegion (P00E, SystemMemory, 0x13C02044, 4)
 Field (P00E, DWordAcc, NoLock, Preserve) { X00E, 32 }
 OperationRegion (P00F, SystemMemory, 0x13C03034, 4)
 Field (P00F, DWordAcc, NoLock, Preserve) { X00F, 32 }
 OperationRegion (P010, SystemMemory, 0x13C03038, 4)
 Field (P010, DWordAcc, NoLock, Preserve) { X010, 32 }
 OperationRegion (P011, SystemMemory, 0x13C0303C, 4)
 Field (P011, DWordAcc, NoLock, Preserve) { X011, 32 }
 OperationRegion (P012, SystemMemory, 0x13C03040, 4)
 Field (P012, DWordAcc, NoLock, Preserve) { X012, 32 }
 OperationRegion (P013, SystemMemory, 0x13C03044, 4)
 Field (P013, DWordAcc, NoLock, Preserve) { X013, 32 }
 OperationRegion (P014, SystemMemory, 0x1586071C, 4)
 Field (P014, DWordAcc, NoLock, Preserve) { X014, 32 }
 OperationRegion (P015, SystemMemory, 0x13EE00EC, 4)
 Field (P015, DWordAcc, NoLock, Preserve) { X015, 32 }
 OperationRegion (P016, SystemMemory, 0x13C11044, 4)
 Field (P016, DWordAcc, NoLock, Preserve) { X016, 32 }
 OperationRegion (P017, SystemMemory, 0x13C11050, 4)
 Field (P017, DWordAcc, NoLock, Preserve) { X017, 32 }
 OperationRegion (P018, SystemMemory, 0x13ED002C, 4)
 Field (P018, DWordAcc, NoLock, Preserve) { X018, 32 }
 OperationRegion (P019, SystemMemory, 0x13ED01D0, 4)
 Field (P019, DWordAcc, NoLock, Preserve) { X019, 32 }
 OperationRegion (P01A, SystemMemory, 0x13EF015C, 4)
 Field (P01A, DWordAcc, NoLock, Preserve) { X01A, 32 }
 OperationRegion (P01B, SystemMemory, 0x13EF0080, 4)
 Field (P01B, DWordAcc, NoLock, Preserve) { X01B, 32 }
 OperationRegion (P01C, SystemMemory, 0x13EE0100, 4)
 Field (P01C, DWordAcc, NoLock, Preserve) { X01C, 32 }
 OperationRegion (P01D, SystemMemory, 0x13EE0104, 4)
 Field (P01D, DWordAcc, NoLock, Preserve) { X01D, 32 }
 OperationRegion (P01E, SystemMemory, 0x13ED0074, 4)
 Field (P01E, DWordAcc, NoLock, Preserve) { X01E, 32 }
 OperationRegion (P01F, SystemMemory, 0x13F00080, 4)
 Field (P01F, DWordAcc, NoLock, Preserve) { X01F, 32 }
 OperationRegion (P020, SystemMemory, 0x13F00004, 4)
 Field (P020, DWordAcc, NoLock, Preserve) { X020, 32 }
 OperationRegion (P021, SystemMemory, 0x13F0007C, 4)
 Field (P021, DWordAcc, NoLock, Preserve) { X021, 32 }
Name (BOBS, Zero)
Name (BERR, Zero)
Name (BCLN, Zero)
Name (BEXT, Zero)
Name (BPHZ, Zero)
Name (BS00, Zero)
Name (BS01, Zero)
Name (BS02, Zero)
Name (BS03, Zero)
Name (BM00, Zero)
Name (BM01, Zero)
Name (BM02, Zero)
Name (BM03, Zero)
Name (BZ00, Zero)
Name (BZ02, Zero)
Name (BA00, Zero)
Name (BA02, Zero)
Name (BCHP, Zero)
Name (BVPT, Zero)
Name (BRWN, Zero)
Name (BRCM, Zero)
Name (BECM, Zero)
Name (BCFG, Zero)
Name (BMEM, Zero)
Name (BWRN, Zero)
Name (BRCE, Zero)
Name (BEPW, Zero)
Name (BECE, Zero)
Name (SCFG, Package (7) {0,0,0,0,0,0,0})
Name (SMEM, Package (7) {0,0,0,0,0,0,0})
OperationRegion (B000, SystemMemory, 0x13F00900, 4)
Field (B000, DWordAcc, NoLock, Preserve) { BSEL, 32 }
OperationRegion (B001, SystemMemory, 0x13ED01B8, 4)
Field (B001, DWordAcc, NoLock, Preserve) { RMAN, 32 }
OperationRegion (B002, SystemMemory, 0x13F00904, 4)
Field (B002, DWordAcc, NoLock, Preserve) { TYP0, 32 }
OperationRegion (B003, SystemMemory, 0x13F00908, 4)
Field (B003, DWordAcc, NoLock, Preserve) { TCTL, 32 }
OperationRegion (B004, SystemMemory, 0x13F0090C, 4)
Field (B004, DWordAcc, NoLock, Preserve) { TLO0, 32 }
OperationRegion (B005, SystemMemory, 0x13F00910, 4)
Field (B005, DWordAcc, NoLock, Preserve) { THI0, 32 }
OperationRegion (B006, SystemMemory, 0x13F00914, 4)
Field (B006, DWordAcc, NoLock, Preserve) { TLIM, 32 }
OperationRegion (B007, SystemMemory, 0x13F00918, 4)
Field (B007, DWordAcc, NoLock, Preserve) { TLO1, 32 }
OperationRegion (B008, SystemMemory, 0x13F0091C, 4)
Field (B008, DWordAcc, NoLock, Preserve) { THI1, 32 }
OperationRegion (B009, SystemMemory, 0x13F008D0, 4)
Field (B009, DWordAcc, NoLock, Preserve) { RERR, 32 }
OperationRegion (B00A, SystemMemory, 0x13F00098, 2)
Field (B00A, WordAcc, NoLock, Preserve) { RTOC, 16 }
OperationRegion (B00B, SystemMemory, 0x13F00018, 4)
Field (B00B, DWordAcc, NoLock, Preserve) { RBUS, 32 }
OperationRegion (B00C, SystemMemory, 0x13F00020, 4)
Field (B00C, DWordAcc, NoLock, Preserve) { RWIN, 32 }
OperationRegion (B00D, SystemMemory, 0x13F00004, 2)
Field (B00D, WordAcc, NoLock, Preserve) { RCMD, 16 }
OperationRegion (B00E, SystemMemory, 0x13F00078, 2)
Field (B00E, WordAcc, NoLock, Preserve) { RDCT, 16 }
OperationRegion (B00F, SystemMemory, 0x13F0008C, 2)
Field (B00F, WordAcc, NoLock, Preserve) { RRCT, 16 }
OperationRegion (B010, SystemMemory, 0x14FFE000, 4)
Field (B010, DWordAcc, NoLock, Preserve) { EVID, 32 }
OperationRegion (B011, SystemMemory, 0x14FFE004, 2)
Field (B011, WordAcc, NoLock, Preserve) { ECMD, 16 }
OperationRegion (B012, SystemMemory, 0x14FFE008, 4)
Field (B012, DWordAcc, NoLock, Preserve) { ECLS, 32 }
OperationRegion (B013, SystemMemory, 0x14FFE00C, 4)
Field (B013, DWordAcc, NoLock, Preserve) { EHDR, 32 }
OperationRegion (B014, SystemMemory, 0x14FFE010, 4)
Field (B014, DWordAcc, NoLock, Preserve) { EB00, 32 }
OperationRegion (B015, SystemMemory, 0x14FFE014, 4)
Field (B015, DWordAcc, NoLock, Preserve) { EB01, 32 }
OperationRegion (B016, SystemMemory, 0x14FFE018, 4)
Field (B016, DWordAcc, NoLock, Preserve) { EB02, 32 }
OperationRegion (B017, SystemMemory, 0x14FFE01C, 4)
Field (B017, DWordAcc, NoLock, Preserve) { EB03, 32 }
OperationRegion (B018, SystemMemory, 0x14FFE02C, 4)
Field (B018, DWordAcc, NoLock, Preserve) { ESUB, 32 }
OperationRegion (B019, SystemMemory, 0x14403000, 4)
Field (B019, DWordAcc, NoLock, Preserve) { CCHP, 32 }
OperationRegion (K000, SystemMemory, 0x14FFE020, 4)
Field (K000, DWordAcc, NoLock, Preserve) { EB04, 32 }
OperationRegion (K001, SystemMemory, 0x14FFE024, 4)
Field (K001, DWordAcc, NoLock, Preserve) { EB05, 32 }
OperationRegion (K002, SystemMemory, 0x14FFE030, 4)
Field (K002, DWordAcc, NoLock, Preserve) { EROM, 32 }
OperationRegion (K003, SystemMemory, 0x13F008F8, 4)
Field (K003, DWordAcc, NoLock, Preserve) { RVER, 32 }
OperationRegion (K004, SystemMemory, 0x13F00100, 4)
Field (K004, DWordAcc, NoLock, Preserve) { RAER, 32 }
OperationRegion (K005, SystemMemory, 0x13F00104, 4)
Field (K005, DWordAcc, NoLock, Preserve) { RAUE, 32 }
OperationRegion (K006, SystemMemory, 0x13F00110, 4)
Field (K006, DWordAcc, NoLock, Preserve) { RACE, 32 }
OperationRegion (K007, SystemMemory, 0x13F0012C, 4)
Field (K007, DWordAcc, NoLock, Preserve) { RAEC, 32 }
OperationRegion (K008, SystemMemory, 0x13F00130, 4)
Field (K008, DWordAcc, NoLock, Preserve) { RAES, 32 }
OperationRegion (K009, SystemMemory, 0x13F00078, 4)
Field (K009, DWordAcc, NoLock, Preserve) { RDSR, 32 }
Method (BLOC, 0, NotSerialized) {
 If ((WENA != One) || (WSTA != 2)) { Return (Zero) }
 Local0 = X001; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != 0x20)) { Return (Zero) }
 Local0 = X000; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != 0x4)) { Return (Zero) }
 Local0 = X008; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X009; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00A; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00B; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00C; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00D; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00E; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00F; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X010; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X011; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X012; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X013; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X014; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1) != 0x1)) { Return (Zero) }
 Local0 = X015; If ((Local0 == 0xFFFFFFFF) || (Local0 & 8)) { Return (Zero) };
 Local0 = X002; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF) != JGET (20))) { Return (Zero) }
 Local0 = X003; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (28))) { Return (Zero) }
 Local0 = X004; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (36))) { Return (Zero) }
 Local0 = X005; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (44))) { Return (Zero) }
 Local0 = X006; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (52))) { Return (Zero) }
 Local0 = X007; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (60))) { Return (Zero) }
 Local0 = X016; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x2) != JGET (180))) { Return (Zero) }
 Local0 = X017; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFE) != JGET (188))) { Return (Zero) }
 Local0 = X017; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1000) != JGET (196))) { Return (Zero) }
 Return (One) }
Method (BPRE, 0, NotSerialized) {
        If (!BLOC ()) { Return (Zero) }
        Local0 = X01E
        Local1 = X01F
        Local2 = X021
        Local3 = RERR
        Return ((Local0 != 0xFFFFFFFF) && ((Local0 & 0x1F) == 0x11) &&
                (Local1 != 0xFFFFFFFF) && (((Local1 >> 16) & 0xBFF) == 0x11) &&
                (Local2 != 0xFFFFFFFF) && (((Local2 & 0x100000) == 0) || (Local1 & 0x20000000)) &&
                (RMAN == 2) && (X018 == One) && (X019 == One) &&
                ((RCMD & 0x0140) == 0) && ((RDCT & 0x000F) == 0) && ((RRCT & 7) == 0) &&
                (Local3 == Zero) && (RVER == Zero) && ((X020 & 0xF9000000) == Zero) && ((RAER & 0xFFFF) == One) && ((RAER & 0xF0000) != Zero) && (RAUE == Zero) && (RACE == Zero) && ((RAEC & 7) == Zero) && ((RAES & 0x7F) == Zero) && ((RDSR & 0xF000F) == Zero) && ((RTOC & 0x1F) == 0) &&
                ((RBUS & 0xFFFFFF) == 0x010100))
    }
Method (VIEW, 1, NotSerialized) {
        If ((WENA != One) || (WSTA != 2)) { Return (Zero) }
        If (!BLOC ()) { Return (Zero) }; If (BSEL != BVPT) { BEXT = One; Return (Zero) }
        If (BVPT == Arg0) { Return (One) }
        BSEL = Arg0
        If (BSEL != Arg0) { Return (Zero) }
        BVPT = Arg0
        Return (One)
    }
Method (OMEM, 0, NotSerialized) {
 If (!VIEW (0)) { Return (Zero) }; If (TCTL != Zero) { BEXT = One; Return (Zero) }
 SMEM[0] = TYP0
 If (DerefOf (SMEM[0]) == 0xFFFFFFFF) { Return (Zero) }
 SMEM[1] = TLO0
 If (DerefOf (SMEM[1]) == 0xFFFFFFFF) { Return (Zero) }
 SMEM[2] = THI0
 If (DerefOf (SMEM[2]) == 0xFFFFFFFF) { Return (Zero) }
 SMEM[3] = TLIM
 If (DerefOf (SMEM[3]) == 0xFFFFFFFF) { Return (Zero) }
 SMEM[4] = TLO1
 If (DerefOf (SMEM[4]) == 0xFFFFFFFF) { Return (Zero) }
 SMEM[5] = THI1
 If (DerefOf (SMEM[5]) == 0xFFFFFFFF) { Return (Zero) }
 SMEM[6] = TCTL
 If (DerefOf (SMEM[6]) == 0xFFFFFFFF) { Return (Zero) }
 BMEM = One
 BMEM = 2; TYP0 = 0x0; If (TYP0 != 0x0) { Return (Zero) }
 BMEM = 3; TLO0 = 0x14403000; If (TLO0 != 0x14403000) { Return (Zero) }
 BMEM = 4; THI0 = 0x0; If (THI0 != 0x0) { Return (Zero) }
 BMEM = 5; TLIM = 0x14404FFF; If (TLIM != 0x14404FFF) { Return (Zero) }
 BMEM = 6; TLO1 = 0x14403000; If (TLO1 != 0x14403000) { Return (Zero) }
 BMEM = 7; THI1 = 0x0; If (THI1 != 0x0) { Return (Zero) }
 BMEM = 8; TCTL = 0x80000000; If (TCTL != 0x80000000) { Return (Zero) }
 Return (One) }
Method (VMEM, 0, NotSerialized) {
 If (BMEM != 8) { Return (Zero) }; If (!VIEW (0)) { Return (Zero) }
 Return ((TYP0 == 0x0) && (TLO0 == 0x14403000) && (THI0 == 0x0) && (TLIM == 0x14404FFF) && (TLO1 == 0x14403000) && (THI1 == 0x0) && (TCTL == 0x80000000)) }
Method (CMEM, 0, NotSerialized) {
 If (!BMEM) { Return (One) }
 If (!VIEW (0)) { Return (Zero) }
 Local0 = TYP0
 If ((Local0 != DerefOf (SMEM[0])) && ((BMEM < 2) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TLO0
 If ((Local0 != DerefOf (SMEM[1])) && ((BMEM < 3) || (Local0 != 0x14403000))) { Return (Zero) }
 Local0 = THI0
 If ((Local0 != DerefOf (SMEM[2])) && ((BMEM < 4) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TLIM
 If ((Local0 != DerefOf (SMEM[3])) && ((BMEM < 5) || (Local0 != 0x14404FFF))) { Return (Zero) }
 Local0 = TLO1
 If ((Local0 != DerefOf (SMEM[4])) && ((BMEM < 6) || (Local0 != 0x14403000))) { Return (Zero) }
 Local0 = THI1
 If ((Local0 != DerefOf (SMEM[5])) && ((BMEM < 7) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TCTL
 If ((Local0 != DerefOf (SMEM[6])) && ((BMEM < 8) || (Local0 != 0x80000000))) { Return (Zero) }
 If (BMEM >= 8) { TCTL = DerefOf (SMEM[6]); If (TCTL != DerefOf (SMEM[6])) { Return (Zero) } }
 If (BMEM >= 7) { THI1 = DerefOf (SMEM[5]); If (THI1 != DerefOf (SMEM[5])) { Return (Zero) } }
 If (BMEM >= 6) { TLO1 = DerefOf (SMEM[4]); If (TLO1 != DerefOf (SMEM[4])) { Return (Zero) } }
 If (BMEM >= 5) { TLIM = DerefOf (SMEM[3]); If (TLIM != DerefOf (SMEM[3])) { Return (Zero) } }
 If (BMEM >= 4) { THI0 = DerefOf (SMEM[2]); If (THI0 != DerefOf (SMEM[2])) { Return (Zero) } }
 If (BMEM >= 3) { TLO0 = DerefOf (SMEM[1]); If (TLO0 != DerefOf (SMEM[1])) { Return (Zero) } }
 If (BMEM >= 2) { TYP0 = DerefOf (SMEM[0]); If (TYP0 != DerefOf (SMEM[0])) { Return (Zero) } }
 BMEM = Zero; Return (One) }
Method (OCFG, 0, NotSerialized) {
 If (!VIEW (1)) { Return (Zero) }; If (TCTL != Zero) { BEXT = One; Return (Zero) }
 SCFG[0] = TYP0
 If (DerefOf (SCFG[0]) == 0xFFFFFFFF) { Return (Zero) }
 SCFG[1] = TLO0
 If (DerefOf (SCFG[1]) == 0xFFFFFFFF) { Return (Zero) }
 SCFG[2] = THI0
 If (DerefOf (SCFG[2]) == 0xFFFFFFFF) { Return (Zero) }
 SCFG[3] = TLIM
 If (DerefOf (SCFG[3]) == 0xFFFFFFFF) { Return (Zero) }
 SCFG[4] = TLO1
 If (DerefOf (SCFG[4]) == 0xFFFFFFFF) { Return (Zero) }
 SCFG[5] = THI1
 If (DerefOf (SCFG[5]) == 0xFFFFFFFF) { Return (Zero) }
 SCFG[6] = TCTL
 If (DerefOf (SCFG[6]) == 0xFFFFFFFF) { Return (Zero) }
 BCFG = One
 BCFG = 2; TYP0 = 0x4; If (TYP0 != 0x4) { Return (Zero) }
 BCFG = 3; TLO0 = 0x14FFE000; If (TLO0 != 0x14FFE000) { Return (Zero) }
 BCFG = 4; THI0 = 0x0; If (THI0 != 0x0) { Return (Zero) }
 BCFG = 5; TLIM = 0x14FFEFFF; If (TLIM != 0x14FFEFFF) { Return (Zero) }
 BCFG = 6; TLO1 = 0x1000000; If (TLO1 != 0x1000000) { Return (Zero) }
 BCFG = 7; THI1 = 0x0; If (THI1 != 0x0) { Return (Zero) }
 BCFG = 8; TCTL = 0x80000000; If (TCTL != 0x80000000) { Return (Zero) }
 Return (One) }
Method (VCFG, 0, NotSerialized) {
 If (BCFG != 8) { Return (Zero) }; If (!VIEW (1)) { Return (Zero) }
 Return ((TYP0 == 0x4) && (TLO0 == 0x14FFE000) && (THI0 == 0x0) && (TLIM == 0x14FFEFFF) && (TLO1 == 0x1000000) && (THI1 == 0x0) && (TCTL == 0x80000000)) }
Method (CCFG, 0, NotSerialized) {
 If (!BCFG) { Return (One) }
 If (!VIEW (1)) { Return (Zero) }
 Local0 = TYP0
 If ((Local0 != DerefOf (SCFG[0])) && ((BCFG < 2) || (Local0 != 0x4))) { Return (Zero) }
 Local0 = TLO0
 If ((Local0 != DerefOf (SCFG[1])) && ((BCFG < 3) || (Local0 != 0x14FFE000))) { Return (Zero) }
 Local0 = THI0
 If ((Local0 != DerefOf (SCFG[2])) && ((BCFG < 4) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TLIM
 If ((Local0 != DerefOf (SCFG[3])) && ((BCFG < 5) || (Local0 != 0x14FFEFFF))) { Return (Zero) }
 Local0 = TLO1
 If ((Local0 != DerefOf (SCFG[4])) && ((BCFG < 6) || (Local0 != 0x1000000))) { Return (Zero) }
 Local0 = THI1
 If ((Local0 != DerefOf (SCFG[5])) && ((BCFG < 7) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TCTL
 If ((Local0 != DerefOf (SCFG[6])) && ((BCFG < 8) || (Local0 != 0x80000000))) { Return (Zero) }
 If (BCFG >= 8) { TCTL = DerefOf (SCFG[6]); If (TCTL != DerefOf (SCFG[6])) { Return (Zero) } }
 If (BCFG >= 7) { THI1 = DerefOf (SCFG[5]); If (THI1 != DerefOf (SCFG[5])) { Return (Zero) } }
 If (BCFG >= 6) { TLO1 = DerefOf (SCFG[4]); If (TLO1 != DerefOf (SCFG[4])) { Return (Zero) } }
 If (BCFG >= 5) { TLIM = DerefOf (SCFG[3]); If (TLIM != DerefOf (SCFG[3])) { Return (Zero) } }
 If (BCFG >= 4) { THI0 = DerefOf (SCFG[2]); If (THI0 != DerefOf (SCFG[2])) { Return (Zero) } }
 If (BCFG >= 3) { TLO0 = DerefOf (SCFG[1]); If (TLO0 != DerefOf (SCFG[1])) { Return (Zero) } }
 If (BCFG >= 2) { TYP0 = DerefOf (SCFG[0]); If (TYP0 != DerefOf (SCFG[0])) { Return (Zero) } }
 BCFG = Zero; Return (One) }
Method (BCOK, 0, NotSerialized) {
        If (!BPRE ()) { Return (Zero) }; If (!VCFG ()) { Return (Zero) }; Return (RCMD == (BRCM | BRCE))
    }
    Method (EOWN, 0, NotSerialized) {
        If (!BCOK ()) { Return (Zero) }
        If (EVID != 0x447514E4) { Return (Zero) }
        If (!BCOK ()) { Return (Zero) }; If (ECMD != (BECM | BECE)) { Return (Zero) }
        Return (One)
    }
// One Windows-owned, bounded PIO sample. BAR geometry was proved by SEC's
// same-boot canary. The second acquisition starts with both BARs unassigned.
Name (BRDS, Zero)
Name (BRST, Zero)
Name (WMRC, Zero)
Name (WMEP, Zero)
// SEC90 CID1, same-boot Windows-owned BCM4375 OTP / CIS shadow read.
// The endpoint is isolated from bus mastering; only the three Samsung pages
// are selected. No OTP programming command or CIS payload store exists here.
Name (CVER, One)
Name (CTVR, One)
Name (CARM, Zero) // Set only inside the first COPR acquisition, never in rollback.
Name (CTMK, Zero) // Entered, selector store/read, OTP first read, store/read, ready.
Name (CSRD, Zero) // Selector readback after its first acquisition store (bit 2).
Name (CORD, Zero) // First OTP Control 1 value, including an error value (bit 3).
Name (CWRD, Zero) // OTP readback after acquisition store (bit 5).

Name (CSTA, Zero)
Name (CATT, Zero)
Name (CERR, Zero)
Name (CRST, Zero)
Name (CCNT, Zero)
Name (COWN, Zero) // selector, OTP Control 1, PMU min resource mask
Name (CCON, Zero) // never compensate against a changed owner
Name (CSAV, Zero)
Name (CCUR, Zero)
Name (COTP, Zero)
Name (CPMU, Zero)
Name (CDAT, Buffer (88) {})

OperationRegion (CSRG, SystemMemory, 0x14FFE074, 4)
Field (CSRG, DWordAcc, NoLock, Preserve) { CWND, 32 }
OperationRegion (CORG, SystemMemory, 0x14404324, 4)
Field (CORG, DWordAcc, NoLock, Preserve) { OWAK, 32 }
OperationRegion (CPRG, SystemMemory, 0x14404618, 4)
Field (CPRG, DWordAcc, NoLock, Preserve) { PWAK, 32 }
OperationRegion (CDRG, SystemMemory, 0x14404120, 88)
Field (CDRG, DWordAcc, NoLock, Preserve) {
    OD00, 32,
    OD01, 32,
    OD02, 32,
    OD03, 32,
    OD04, 32,
    OD05, 32,
    OD06, 32,
    OD07, 32,
    OD08, 32,
    OD09, 32,
    OD0A, 32,
    OD0B, 32,
    OD0C, 32,
    OD0D, 32,
    OD0E, 32,
    OD0F, 32,
    OD10, 32,
    OD11, 32,
    OD12, 32,
    OD13, 32,
    OD14, 32,
    OD15, 32
}
CreateDWordField (CDAT, 0, OS00)
CreateDWordField (CDAT, 4, OS01)
CreateDWordField (CDAT, 8, OS02)
CreateDWordField (CDAT, 12, OS03)
CreateDWordField (CDAT, 16, OS04)
CreateDWordField (CDAT, 20, OS05)
CreateDWordField (CDAT, 24, OS06)
CreateDWordField (CDAT, 28, OS07)
CreateDWordField (CDAT, 32, OS08)
CreateDWordField (CDAT, 36, OS09)
CreateDWordField (CDAT, 40, OS0A)
CreateDWordField (CDAT, 44, OS0B)
CreateDWordField (CDAT, 48, OS0C)
CreateDWordField (CDAT, 52, OS0D)
CreateDWordField (CDAT, 56, OS0E)
CreateDWordField (CDAT, 60, OS0F)
CreateDWordField (CDAT, 64, OS10)
CreateDWordField (CDAT, 68, OS11)
CreateDWordField (CDAT, 72, OS12)
CreateDWordField (CDAT, 76, OS13)
CreateDWordField (CDAT, 80, OS14)
CreateDWordField (CDAT, 84, OS15)


// Revalidate the actual PCI function, both decoders, both routes and the
// assigned BAR after every window change and before each backplane access.
Method (CGAT, 0, NotSerialized) {
    If (CCON || (CATT != One) || (WSTA != 2) || (BPHZ != 5) ||
        (BOBS != One) || (BCHP != 0x10054375) || (BECE != 2) || (BRCE != 2)) {
        Return (Zero)
    }
    If (!BPRE ()) { Return (Zero) }
    If (!VMEM ()) { Return (Zero) }
    If (!EOWN ()) { Return (Zero) }
    If ((RCMD != 2) || (RWIN != 0x14401440)) { Return (Zero) }
    If (EB00 != 0x14400004) { Return (Zero) }
    If (!EOWN ()) { Return (Zero) }; If (EB01) { Return (Zero) }
    If (!EOWN ()) { Return (Zero) }; If (EB02 != 4) { Return (Zero) }
    If (!EOWN ()) { Return (Zero) }; If (EB03) { Return (Zero) }
    Return (One)
}
Method (CWIN, 1, NotSerialized) {
    If (!CGAT ()) { CCON = One; Return (Zero) }
    If (CWND != Arg0) { CCON = One; Return (Zero) }
    Return (One)
}
// Named original pages only. A refused selector store may still leave the
// previously verified page selected. An unexpected third value fences cleanup.
Method (CPAG, 1, NotSerialized) {
    If ((Arg0 != 0x18000000) && (Arg0 != 0x18010000) && (Arg0 != 0x18011000) &&
        (Arg0 != 0x18012000) && (Arg0 != CSAV)) { Return (Zero) }
    If (!CWIN (CCUR)) { Return (Zero) }
    If (CCUR == Arg0) { Return (One) }
    COWN |= One
    If (CARM) { CTMK |= 0x02 }
    CWND = Arg0
    If (!CGAT ()) { CCON = One; Return (Zero) }
    Local0 = CWND
    If (CARM) { CSRD = Local0; CTMK |= 0x04 }
    If (Local0 == Arg0) { CCUR = Arg0; Return (One) }
    If (Local0 != CCUR) { CCON = One }
    Return (Zero)
}

// Decode only the 88 bytes captured in this boot. An unknown VID is useful
// identification evidence, but cannot authorize any calibration profile.
Name (QCID, 2)
Name (QSIG, Zero)
OperationRegion (QAP0, SystemMemory, 0x14404000, 4)
Field (QAP0, DWordAcc, NoLock, Preserve) { QCHP, 32 }
Name (QECO, Zero) // observed original zero echoed after issuing the OTP write
Name (QRET, Zero) // saved OTP value explicitly written and confirmed
Name (QSTA, Zero) // 1 invalid, 2 valid unknown, 3 mapped to stock package
Name (QVID, Zero)
Name (QBRD, Zero)
Name (QPRF, Zero) // 1 SEMCO CS01, 2/3/4 Murata ES41/42/43

Method (QPAR, 0, NotSerialized) {
    If (!CSTA || CERR || (CCNT != 22) || !CRST || COWN || CCON ||
        BEXT || (BRST != One) || (BCLN != One) || (WRSL != 3) || (WSTA != 4)) { Return }
    QSTA = One
    If (DerefOf (CDAT [Zero]) != 0x80) { Return }
    Local0 = Zero
    Local4 = Zero // VID
    Local5 = Zero // board type
    Local7 = Zero // VID present, including an unsupported two-byte value
    While (Local0 < 88) {
        Local1 = DerefOf (CDAT [Local0])
        If (!(Local7 && Local5) && (Local1 != 0x80)) { Return }
        If (Local1 == 0xFF) { Break }
        If (!Local1) { Local0++; Continue }
        If ((88 - Local0) < 2) {
            If (Local7 && Local5 && (Local1 != 0x80)) { Break }
            Return
        }
        Local2 = DerefOf (CDAT [Local0 + One])
        If (Local2 > (86 - Local0)) {
            If (Local7 && Local5) {
                If (Local1 != 0x80) { Break }
                If (Local0 < 86) {
                    Local3 = DerefOf (CDAT [Local0 + 2])
                    If ((Local3 != 0x81) && (Local3 != 0x1B)) { Break }
                }
            }
            Return
        }
        If (Local1 == 0x80) {
            If (!Local2) { Return }
            Local3 = DerefOf (CDAT [Local0 + 2])
            If (Local3 == 0x81) {
                If (Local2 != 3) { Return }
                Local6 = DerefOf (CDAT [Local0 + 3]) | (DerefOf (CDAT [Local0 + 4]) << 8)
                If (Local7 && (Local4 != Local6)) { Return }
                Local4 = Local6; Local7 = One
            }
            If (Local3 == 0x1B) {
                If (Local2 < 2) { Return }
                Local6 = DerefOf (CDAT [Local0 + 3])
                If (!Local6 || (Local5 && ((Local5 & 0xFF) != Local6))) { Return }
                If (!Local5) {
                    Local5 = Local6
                    If (Local2 >= 3) { Local5 |= (DerefOf (CDAT [Local0 + 4]) << 8) }
                }
            }
        }
        Local0 += Local2 + 2
    }
    If (!Local7 || !Local5) { Return }
    QVID = Local4; QBRD = Local5; QSTA = 2
    If ((Local4 == 0x3351) || (Local4 == 0x3353)) { QPRF = One }
    If ((Local4 >= 0x2241) && (Local4 <= 0x2243)) { QPRF = Local4 - 0x223F }
    If (QPRF) { QSTA = 3 }
}

Method (COPR, 1, NotSerialized) {
    If (!CPAG (0x18010000)) { Return (Zero) }
    If (!CWIN (0x18010000)) { Return (Zero) }
    Local0 = OWAK
    If (CARM) { CORD = Local0; CTMK |= 0x08 }
    If (Local0 == 0xFFFFFFFF) { Return (Zero) }
    If (Arg0 == Zero) {
        COTP = Local0
        Local1 = 0x00FA0000
    } Else {
        If (!(COWN & 2)) { Return (Zero) }
        If ((Local0 != 0x00FA0000) && (Local0 != COTP)) { CCON = One; Return (Zero) }
        Local1 = COTP
    }
    // The selector, OTP page and control owner are still held. Always replay
    // the saved value after an issued write, including read-as-original.
    If ((Local0 != Local1) || Arg0) {
        If (!CWIN (0x18010000)) { Return (Zero) }
        If (OWAK != Local0) { CCON = One; Return (Zero) }
        If (!CWIN (0x18010000)) { Return (Zero) }
        COWN |= 2
        If (CARM) { CTMK |= 0x10 }
        OWAK = Local1
        If (!CWIN (0x18010000)) { Return (Zero) }
        Local2 = OWAK
        If (CARM) { CWRD = Local2; CTMK |= 0x20 }
        If (!Arg0 && !Local0 && !Local2) {
            QECO = One
            Return (One)
        }
        If (Local2 != Local1) {
            If (Local2 != Local0) { CCON = One }
            Return (Zero)
        }
    }
    If (Arg0) { QRET = One; COWN &= ~2 }
    Return (One)
}
Method (CPMR, 1, NotSerialized) {
    If (!CPAG (0x18012000)) { Return (Zero) }
    If (!CWIN (0x18012000)) { Return (Zero) }
    Local0 = PWAK
    If (Local0 == 0xFFFFFFFF) { Return (Zero) }
    If (Arg0 == Zero) {
        CPMU = Local0
        Local1 = 0x0E4FFFFF
    } Else {
        If (!(COWN & 4)) { Return (Zero) }
        If ((Local0 != 0x0E4FFFFF) && (Local0 != CPMU)) { CCON = One; Return (Zero) }
        Local1 = CPMU
    }
    If (Local0 != Local1) {
        If (!CWIN (0x18012000)) { Return (Zero) }
        If (PWAK != Local0) { CCON = One; Return (Zero) }
        If (!CWIN (0x18012000)) { Return (Zero) }
        COWN |= 4
        PWAK = Local1
        If (!CWIN (0x18012000)) { Return (Zero) }
        Local2 = PWAK
        If (Local2 != Local1) {
            If (Local2 != Local0) { CCON = One }
            Return (Zero)
        }
    }
    If (Arg0) { COWN &= ~4 }
    Return (One)
}

Method (CFET, 0, NotSerialized) {
    CERR = 3
    CERR = 7
    If (!CPAG (0x18000000)) { Return }
    If (!CWIN (0x18000000)) { Return }
    QSIG = QCHP
    If (QSIG != BCHP) { Return }
    CERR = 3
    CTMK = One
    CARM = One
    Local0 = COPR (Zero)
    CARM = Zero
    If (!Local0) { Return }
    CTMK |= 0x40
    CERR = 4
    If (!CPMR (Zero)) { Return }
    CERR = 5
    If (!CPAG (0x18011000)) { Return }
    If (!CWIN (0x18011000)) { Return }; OS00 = OD00; CCNT = 1
    If (!CWIN (0x18011000)) { Return }; OS01 = OD01; CCNT = 2
    If (!CWIN (0x18011000)) { Return }; OS02 = OD02; CCNT = 3
    If (!CWIN (0x18011000)) { Return }; OS03 = OD03; CCNT = 4
    If (!CWIN (0x18011000)) { Return }; OS04 = OD04; CCNT = 5
    If (!CWIN (0x18011000)) { Return }; OS05 = OD05; CCNT = 6
    If (!CWIN (0x18011000)) { Return }; OS06 = OD06; CCNT = 7
    If (!CWIN (0x18011000)) { Return }; OS07 = OD07; CCNT = 8
    If (!CWIN (0x18011000)) { Return }; OS08 = OD08; CCNT = 9
    If (!CWIN (0x18011000)) { Return }; OS09 = OD09; CCNT = 10
    If (!CWIN (0x18011000)) { Return }; OS0A = OD0A; CCNT = 11
    If (!CWIN (0x18011000)) { Return }; OS0B = OD0B; CCNT = 12
    If (!CWIN (0x18011000)) { Return }; OS0C = OD0C; CCNT = 13
    If (!CWIN (0x18011000)) { Return }; OS0D = OD0D; CCNT = 14
    If (!CWIN (0x18011000)) { Return }; OS0E = OD0E; CCNT = 15
    If (!CWIN (0x18011000)) { Return }; OS0F = OD0F; CCNT = 16
    If (!CWIN (0x18011000)) { Return }; OS10 = OD10; CCNT = 17
    If (!CWIN (0x18011000)) { Return }; OS11 = OD11; CCNT = 18
    If (!CWIN (0x18011000)) { Return }; OS12 = OD12; CCNT = 19
    If (!CWIN (0x18011000)) { Return }; OS13 = OD13; CCNT = 20
    If (!CWIN (0x18011000)) { Return }; OS14 = OD14; CCNT = 21
    If (!CWIN (0x18011000)) { Return }; OS15 = OD15; CCNT = 22
    If (!CWIN (0x18011000)) { Return }
    // The hardware can return ordinary all-ones data. Bind completeness
    // to the two required control settings as well as the link and selector.
    If (!CPAG (0x18010000)) { Return }
    If (!CWIN (0x18010000)) { Return }
    Local0 = OWAK
    If ((Local0 != 0x00FA0000) && !(QECO && !Local0 && !COTP)) {
        If (Local0 != COTP) { CCON = One }
        Return
    }
    If (!CPAG (0x18012000)) { Return }
    If (!CWIN (0x18012000)) { Return }
    Local0 = PWAK
    If (Local0 != 0x0E4FFFFF) {
        If (Local0 != CPMU) { CCON = One }
        Return
    }
    CSTA = One
    CERR = Zero
}

Name (CQNM, Zero)
Name (IRPL, Zero)
OperationRegion (IQR0, SystemMemory, 0x13ED0000, 4)
Field (IQR0, DWordAcc, NoLock, Preserve) { IQF0, 32 }
Name (IRLV, Zero)
OperationRegion (IQR1, SystemMemory, 0x13ED0004, 4)
Field (IQR1, DWordAcc, NoLock, Preserve) { IQF1, 32 }
Name (IRSP, Zero)
OperationRegion (IQR2, SystemMemory, 0x13ED0008, 4)
Field (IQR2, DWordAcc, NoLock, Preserve) { IQF2, 32 }
Name (IEPL, Zero)
OperationRegion (IQR3, SystemMemory, 0x13ED000C, 4)
Field (IQR3, DWordAcc, NoLock, Preserve) { IQF3, 32 }
Name (IELV, Zero)
OperationRegion (IQR4, SystemMemory, 0x13ED0010, 4)
Field (IQR4, DWordAcc, NoLock, Preserve) { IQF4, 32 }
Name (IESP, Zero)
OperationRegion (IQR5, SystemMemory, 0x13ED0014, 4)
Field (IQR5, DWordAcc, NoLock, Preserve) { IQF5, 32 }
Method (CPRB, 0, NotSerialized) {
    If (CATT || (WENA != One) || (WSTA != 2) || (BPHZ != 5) || !BOBS) { Return }
    CATT = One
    CERR = One
    If (!CGAT ()) { Return }
    IRPL = IQF0
    CQNM = 1
    IRLV = IQF1
    CQNM = 2
    IRSP = IQF2
    CQNM = 3
    IEPL = IQF3
    CQNM = 4
    IELV = IQF4
    CQNM = 5
    IESP = IQF5
    CQNM = 6
    CERR = 2
    CSAV = CWND
    If ((CSAV != Zero) && (CSAV != 0x18000000) && (CSAV != 0x18010000) &&
        (CSAV != 0x18011000) && (CSAV != 0x18012000)) { CCON = One; Return }
    CCUR = CSAV
    CFET ()
    // Keep the temporary PMU resources available until OTP control is back.
    If (CCON) { CERR = 6; Return }
    If (COWN & 2) { If (!COPR (One)) { CERR = 6; Return } }
    If (COWN & 4) { If (!CPMR (One)) { CERR = 6; Return } }
    If (COWN & One) {
        If (!CPAG (CSAV)) { CERR = 6; Return }
        COWN &= ~One
    }
    If (!CWIN (CSAV)) { CERR = 6; Return }
    CRST = One
}

Method (BPRB, 0, NotSerialized) {
    If ((WENA != One) || (WSTA != 2) || BPHZ) { Return }
    BPHZ = One
    BERR = One
    If (!BPRE ()) { Return }
    Local0 = BSEL
    If (Local0 > One) { BEXT = One; Return }
    BSAV = Local0
    BVPT = Local0
    BPHZ = 2
    BRCM = RCMD
    If (BRCM != Zero) { BEXT = One; Return }

    BERR = 2
    If (!OCFG ()) { Return }; If (!BCOK ()) { Return }
    If (EVID != 0x447514E4) { BEXT = One; Return }
    If (!BCOK ()) { Return }
    BECM = ECMD
    If (BECM != Zero) { BEXT = One; Return }
    If (!EOWN ()) { Return }
    If (ECLS != 0x02800005) { BEXT = One; Return }
    If (!EOWN ()) { Return }
    If (ESUB != 0x437514E4) { BEXT = One; Return }
    If (!EOWN ()) { Return }
    If (EHDR & 0x00FF0000) { BEXT = One; Return }
    BERR = 3
    If (!EOWN ()) { Return }; BS00 = EB00
    If (!EOWN ()) { Return }; BS01 = EB01
    If (!EOWN ()) { Return }; BS02 = EB02
    If (!EOWN ()) { Return }; BS03 = EB03
    If ((BS00 != 4) || BS01 || (BS02 != 4) || BS03) { BEXT = One; Return }
    If (!EOWN ()) { Return }; If (EB04) { BEXT = One; Return }
    If (!EOWN ()) { Return }; If (EB05) { BEXT = One; Return }
    If (!EOWN ()) { Return }; If (EROM) { BEXT = One; Return }

    BERR = 6
    BPHZ = 4
    If (!OMEM ()) { Return }; If (!VMEM ()) { Return }; If (!EOWN ()) { Return }
    BRWN = RWIN
    If ((BRWN != Zero) && (BRWN != 0x0000FFF0)) { BEXT = One; Return }
    BWRN = One
    RWIN = 0x14401440
    If (RWIN != 0x14401440) { Return }
    If (!EOWN ()) { Return }
    BEPW = One
    EB00 = 0x14400004
    If (!EOWN ()) { Return }
    Local0 = EB00
    If (Local0 != 0x14400004) { Return }
    BA00 = Local0 & 0xFFFFFFF0

    BERR = 7
    If (!EOWN ()) { Return }; If (EB01) { Return }
    If (!EOWN ()) { Return }; If (EB02 != 4) { Return }
    If (!EOWN ()) { Return }; If (EB03) { Return }
    If (!VMEM ()) { Return }; If (!EOWN ()) { Return }; If (RWIN != 0x14401440) { Return }
    BECE = 2
    ECMD = 2
    If (!EOWN ()) { Return }
    BRCE = 2
    RCMD = 2
    If (!EOWN ()) { Return }; If (EB00 != 0x14400004) { Return }
    If (!EOWN ()) { Return }; If (EB01) { Return }
    If (!EOWN ()) { Return }; If (EB02 != 4) { Return }
    If (!EOWN ()) { Return }; If (EB03) { Return }
    If (!EOWN ()) { Return }; If (ECLS != 0x02800005) { Return }
    If (!EOWN ()) { Return }; If (ESUB != 0x437514E4) { Return }
    If (!EOWN ()) { Return }; WMEP = ECMD
    WMRC = RCMD
    If ((WMEP != 2) || (WMRC != 2) || (RWIN != 0x14401440)) { Return }
    If (!VMEM ()) { Return }; If (!BPRE ()) { Return }
    BPHZ = 5
    BERR = 8
    BRDS = One
    BCHP = CCHP
    If (BCHP != 0x10054375) { Return }; If (!EOWN ()) { Return }
    BOBS = One
    BERR = Zero
    CPRB ()
}
Name (BSAV, Zero)
Method (CREN, 0, NotSerialized) { If (!BLOC ()) { Return (Zero) }
        If (BRCE) {
            Local0 = RCMD
            If ((Local0 != BRCM) && (Local0 != (BRCM | 2))) { Return (Zero) }
            If (Local0 != BRCM) { RCMD = BRCM }
            If (RCMD != BRCM) { Return (Zero) }
            BRCE = Zero
        }
        Return (One)
    }
    Method (CEPN, 0, NotSerialized) {
    If (BECE) {
        If (!BCOK ()) { Return (Zero) }; If (EVID != 0x447514E4) { Return (Zero) }
        If (!BCOK ()) { Return (Zero) }
        Local0 = ECMD
        If ((Local0 != Zero) && (Local0 != 2)) { Return (Zero) }
        If (Local0 == 2) {
            If (!BCOK ()) { Return (Zero) }
            ECMD = Zero
        }
        BECE = Zero
        If (!EOWN ()) { Return (Zero) }
    }
    If (BEPW) {
        // Only BAR0-low was written. Refuse a third value on the BAR,
        // an externally assigned BAR2, or either high half changing.
        If (!EOWN ()) { Return (Zero) }; If (EB01 != BS01) { Return (Zero) }
        If (!EOWN ()) { Return (Zero) }; If (EB02 != BS02) { Return (Zero) }
        If (!EOWN ()) { Return (Zero) }; If (EB03 != BS03) { Return (Zero) }
        If (!EOWN ()) { Return (Zero) }; Local0 = EB00
        If ((Local0 != BS00) && (Local0 != 0x14400004)) { Return (Zero) }
        If (Local0 != BS00) {
            If (!EOWN ()) { Return (Zero) }
            EB00 = BS00
        }
        If (!EOWN ()) { Return (Zero) }; If (EB00 != BS00) { Return (Zero) }
        BEPW = Zero
    }
    Return (One)
}
Method (CBRW, 0, NotSerialized) { If (!BLOC ()) { Return (Zero) }; If (BWRN) {
            Local0 = RWIN
            If ((Local0 != 0x14401440) && (Local0 != BRWN)) { Return (Zero) }
            RWIN = BRWN
            If (RWIN != BRWN) { Return (Zero) }
            BWRN = Zero
        }
        Return (One)
    }
    Method (BCLR, 0, NotSerialized) {
        If (BPHZ < 2) { Return (One) }; If (!BLOC ()) { Return (Zero) }
        Local0 = CREN ()
        If (Local0) { Local1 = CEPN () } Else { Local1 = Zero }
        Local2 = CBRW (); Local3 = CMEM (); Local4 = CCFG (); Local5 = VIEW (BSAV)
        Return (Local0 && Local1 && Local2 && Local3 && Local4 && Local5)
    }
OperationRegion (DBLK, SystemMemory, 0x13ED0034, 4)
Field (DBLK, DWordAcc, NoLock, Preserve) { DBUS, 32 }
OperationRegion (DLRG, SystemMemory, 0x13ED02F0, 4)
Field (DLRG, DWordAcc, NoLock, Preserve) { DL12, 32 }
Name (DMSK, Package (26) { 0xf, 0xf0f, 0xf00000, 0xf00000, 0xf0f, 0xf00000, 0x300000, 0x300000, 0x300000, 0x300000, 0x300000, 0x300000, 0x300000, 0x3, 0x3, 0x3, 0x3, 0x3, 0x1, 0x40, 0x80, 0xffffffff, 0xffffffff, 0xffffffff, 0x8, 0xffffffff })
Name (DVAL, Package (26) { 0x3, 0x303, 0x0, 0x300000, 0x102, 0x100000, 0x300000, 0x300000, 0x300000, 0x300000, 0x300000, 0x300000, 0x300000, 0x3, 0x3, 0x3, 0x3, 0x3, 0x1, 0x0, 0x0, 0xc0, 0x7e, 0x0, 0x8, 0x1 })
Name (DSAV, Package (26) {Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero,Zero})
Method (DRED, 1, NotSerialized) {
 If (Arg0 == 0) { Return (X002) }
 If (Arg0 == 1) { Return (X003) }
 If (Arg0 == 2) { Return (X004) }
 If (Arg0 == 3) { Return (X005) }
 If (Arg0 == 4) { Return (X006) }
 If (Arg0 == 5) { Return (X007) }
 If (Arg0 == 6) { Return (X008) }
 If (Arg0 == 7) { Return (X009) }
 If (Arg0 == 8) { Return (X00A) }
 If (Arg0 == 9) { Return (X00B) }
 If (Arg0 == 10) { Return (X00C) }
 If (Arg0 == 11) { Return (X00D) }
 If (Arg0 == 12) { Return (X00E) }
 If (Arg0 == 13) { Return (X00F) }
 If (Arg0 == 14) { Return (X010) }
 If (Arg0 == 15) { Return (X011) }
 If (Arg0 == 16) { Return (X012) }
 If (Arg0 == 17) { Return (X013) }
 If (Arg0 == 18) { Return (X014) }
 If (Arg0 == 19) { Return (X01C) }
 If (Arg0 == 20) { Return (X01D) }
 If (Arg0 == 21) { Return (X01B) }
 If (Arg0 == 22) { Return (X01A) }
 If (Arg0 == 23) { Return (DL12) }
 If (Arg0 == 24) { Return (X015) }
 If (Arg0 == 25) { Return (X019) }
 Return (0xFFFFFFFF) }
Method (DWRT, 2, NotSerialized) {
 If (Arg0 == 0) { X002 = Arg1; Return (One) }
 If (Arg0 == 1) { X003 = Arg1; Return (One) }
 If (Arg0 == 2) { X004 = Arg1; Return (One) }
 If (Arg0 == 3) { X005 = Arg1; Return (One) }
 If (Arg0 == 4) { X006 = Arg1; Return (One) }
 If (Arg0 == 5) { X007 = Arg1; Return (One) }
 If (Arg0 == 6) { X008 = Arg1; Return (One) }
 If (Arg0 == 7) { X009 = Arg1; Return (One) }
 If (Arg0 == 8) { X00A = Arg1; Return (One) }
 If (Arg0 == 9) { X00B = Arg1; Return (One) }
 If (Arg0 == 10) { X00C = Arg1; Return (One) }
 If (Arg0 == 11) { X00D = Arg1; Return (One) }
 If (Arg0 == 12) { X00E = Arg1; Return (One) }
 If (Arg0 == 13) { X00F = Arg1; Return (One) }
 If (Arg0 == 14) { X010 = Arg1; Return (One) }
 If (Arg0 == 15) { X011 = Arg1; Return (One) }
 If (Arg0 == 16) { X012 = Arg1; Return (One) }
 If (Arg0 == 17) { X013 = Arg1; Return (One) }
 If (Arg0 == 18) { X014 = Arg1; Return (One) }
 If (Arg0 == 19) { X01C = Arg1; Return (One) }
 If (Arg0 == 20) { X01D = Arg1; Return (One) }
 If (Arg0 == 21) { X01B = Arg1; Return (One) }
 If (Arg0 == 22) { X01A = Arg1; Return (One) }
 If (Arg0 == 23) { DL12 = Arg1; Return (One) }
 If (Arg0 == 24) { X015 = Arg1; Return (One) }
 If (Arg0 == 25) { X019 = Arg1; Return (One) }
 Return (Zero) }
Method (DEXP, 1, NotSerialized) {
 If (Arg0 == 0) { Return (JGET (16)) }
 If (Arg0 == 1) { Return (JGET (24)) }
 If (Arg0 == 2) { Return (JGET (32)) }
 If (Arg0 == 3) { Return (JGET (40)) }
 If (Arg0 == 4) { Return (JGET (48)) }
 If (Arg0 == 5) { Return (JGET (56)) }
 If (Arg0 == 6) { Return (JGET (64)) }
 If (Arg0 == 7) { Return (JGET (72)) }
 If (Arg0 == 8) { Return (JGET (80)) }
 If (Arg0 == 9) { Return (JGET (88)) }
 If (Arg0 == 10) { Return (JGET (96)) }
 If (Arg0 == 11) { Return (JGET (104)) }
 If (Arg0 == 12) { Return (JGET (112)) }
 If (Arg0 == 13) { Return (JGET (120)) }
 If (Arg0 == 14) { Return (JGET (128)) }
 If (Arg0 == 15) { Return (JGET (136)) }
 If (Arg0 == 16) { Return (JGET (144)) }
 If (Arg0 == 17) { Return (JGET (152)) }
 If (Arg0 == 18) { Return (JGET (160)) }
 If (Arg0 == 19) { Return (0x40) }
 If (Arg0 == 20) { Return (0x80) }
 If (Arg0 == 21) { Return (0xC1) }
 If (Arg0 == 22) { Return (0xFE) }
 If (Arg0 == 23) { Return (0x4) }
 If (Arg0 == 24) { Return (JGET (168)) }
 If (Arg0 == 25) { Return (Zero) }
 Return (0xFFFFFFFF) }
// Driver-owned PCIe0 root port only. The firmware/endpoint are not started.
// WFI0._INI always executes the original guarded retirement before this lease.
Name (DVER, One)
Name (DSTA, Zero)
Name (DHWM, Zero)
Name (DTOK, Zero)
Name (DLAS, Zero)
Name (DREL, Zero)
Name (DWHO, Zero)
Name (DCAN, Zero)
Name (DERR, Zero)
Name (DIDX, Zero)
Name (DOLD, Zero)
Name (DNEW, Zero)
Name (DCHG, Zero)
Name (DBAK, Zero)
Name (DDEP, Zero)
Name (DCON, Zero)
Name (DPER, 0xFFFFFFFF)
Name (DRAI, 0xFFFFFFFF)
Name (DIEN, 0xFFFFFFFF)
Name (DRCO, 0xFFFFFFFF)
Name (DECO, 0xFFFFFFFF)
Name (DVPT, 0xFFFFFFFF)
Name (DWIN, Zero)

// GPIO DAT, mode and original state were admitted by the two SEC passes.
Method (DISO, 0, NotSerialized) {
    Local0 = X000; Local1 = X001
    DPER = (Local0 & 4); DRAI = (Local1 & 0x20)
    Return ((Local0 != 0xFFFFFFFF) && (Local1 != 0xFFFFFFFF) && !DPER && !DRAI)
}
// AML logical operators evaluate both operands. Separate return guards before
// dependent MMIO, even where C short-circuit expressions would be equivalent.
Method (DCLK, 0, NotSerialized) {
    Local0 = 6
    While (Local0 < 19) {
        Local1 = DRED (Local0)
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & DerefOf (DMSK[Local0])) != DerefOf (DVAL[Local0]))) { Return (Zero) }
        Local0++
    }
    Return (One)
}
// Only call while all PCIe clock gates, qch and the PHY power gate are held.
// N976N KOR12 host-v0: APP_REQ_EXIT_L1, XMIT_PME_TURNOFF. The existing
// M000 owns EXIT_L1_MODE bits 0/4 under training slot 6. IQF0 is IRQ_PULSE.
OperationRegion (ZRG0, SystemMemory, 0x13ED0040, 4)
Field (ZRG0, DWordAcc, NoLock, Preserve) { ZREQ, 32 }
OperationRegion (ZRG1, SystemMemory, 0x13ED004C, 4)
Field (ZRG1, DWordAcc, NoLock, Preserve) { ZXMT, 32 }
Name (ZVER, One)
Name (ZTOK, Zero)
Name (ZSTG, Zero)
Name (ZERR, Zero)
Name (ZACK, 0xFFFFFFFF)
Name (ZL23, 0xFFFFFFFF)
Name (ZEND, 0xFFFFFFFF)
Name (ZENA, 0xFFFFFFFF)
Name (ZACN, Zero)
Name (ZLCN, Zero)

// First failure/stage survives the next acquisition and idempotent releases.
Method (ZBAD, 1, NotSerialized) {
    If (!ZERR) { ZERR = Arg0 }
    Return (Zero)
}
Method (ZPAD, 2, NotSerialized) {
    If (!ZTOK || (ZTOK != DTOK) || (ZTOK != DHWM) || (YTOK != DTOK) ||
        (YWHO != 3) || (DSTA != 3) || DCON || (DDEP != 26) ||
        (DOLD != 0x03FFFFFF) || (DNEW != 0x03FFFFFF) || LCFG || LMEM || LEXT) { Return (Zero) }
    If (!TPAD ()) { Return (Zero) }
    Local0 = X000; Local1 = X001; Local2 = X015
    If ((Local0 == 0xFFFFFFFF) || (Local1 == 0xFFFFFFFF) || (Local2 == 0xFFFFFFFF)) { Return (Zero) }
    Return (((Local0 & 4) == Arg0) && ((Local1 & 0x20) == 0x20) &&
            (Local2 & 8) && (X019 == One) && (X018 == Arg1))
}
// Check every training owner again after the wait, before touching PERST#.
Method (ZCHK, 0, NotSerialized) {
    If ((TOWN != 0x0BFFFFFF) || !ZPAD (4, One)) { Return (Zero) }
    If (!LWND (9)) { Return (Zero) }
    Local0 = Zero
    While (Local0 < 28) {
        If (TOWN & (One << Local0)) {
            Local1 = TRED (Local0); Local2 = DerefOf (TMSK[Local0])
            If ((Local0 == 25) && TSCQ && !DerefOf (TSAV[25]) && (Local1 != 0xFFFFFFFF) && !(Local1 & Local2)) { TLST[25] = Zero }
            If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != DerefOf (TLST[Local0]))) { Return (Zero) }
        }
        Local0++
    }
    Return (One)
}
// Exact transient ownership at the current phase. Never clear other pulse bits.
Method (ZBUS, 1, NotSerialized) {
    If (!ZPAD (4, One)) { Return (Zero) }
    Local0 = M000
    Return ((Local0 != 0xFFFFFFFF) && ((Local0 & 0x11) == 0x10) &&
            (ZREQ == One) && (ZXMT == Arg0))
}
Method (ZPME, 0, NotSerialized) {
    ZSTG = One
    If (!ZCHK ()) { Return (ZBAD (One)) }
    If (DerefOf (TSAV[1]) || DerefOf (TSAV[27]) ||
        (DerefOf (TLST[1]) != 4) || (DerefOf (TLST[27]) != One) ||
        (DerefOf (TLST[6]) != 0x11) || ZREQ || ZXMT) { Return (ZBAD (2)) }
    Local0 = X01E; Local1 = Local0 & 31
    If ((Local0 == 0xFFFFFFFF) || (Local1 < 0x0D) || (Local1 > 0x14)) { Return (ZBAD (3)) }
    ZACK = IQF0
    If ((ZACK == 0xFFFFFFFF) || (ZACK & 0x40000)) { Return (ZBAD (4)) }
    ZREQ = One
    If (ZREQ != One) { Return (ZBAD (5)) }
    If (!TSET (6, 0x10, 0x11)) { Return (ZBAD (5)) }
    If (!ZBUS (Zero)) { Return (ZBAD (5)) }
    ZACK = IQF0
    If ((ZACK == 0xFFFFFFFF) || (ZACK & 0x40000)) { Return (ZBAD (4)) }
    ZSTG = 2; ZXMT = One
    While (ZACN < 21) {
        If (!ZBUS (One)) { Return (ZBAD (6)) }
        ZACK = IQF0; ZACN++
        If (ZACK == 0xFFFFFFFF) { Return (ZBAD (7)) }
        If (ZACK & 0x40000) { Break }
        If (ZACN < 21) { Sleep (One) }
    }
    If (!ZBUS (One)) { Return (ZBAD (6)) }
    If (!(ZACK & 0x40000)) {
        // No ACK: retire the owned transmit request only. Never cut the link.
        ZXMT = Zero
        If (!ZBUS (Zero)) { Return (ZBAD (8)) }
        If (!TSET (6, 0x11, 0x10)) { Return (ZBAD (8)) }
        If (!ZPAD (4, One)) { Return (ZBAD (8)) }
        If ((ZREQ != One) || ZXMT) { Return (ZBAD (8)) }
        ZREQ = Zero
        If (ZREQ) { Return (ZBAD (8)) }
        Return (ZBAD (9))
    }
    ZSTG = 3; Stall (10)
    If (!ZBUS (One)) { Return (ZBAD (6)) }
    ZXMT = Zero
    If (!ZBUS (Zero)) { Return (ZBAD (8)) }
    Local0 = IQF0
    If ((Local0 == 0xFFFFFFFF) || !(Local0 & 0x40000)) { Return (ZBAD (10)) }
    IQF0 = 0x40000
    Local0 = IQF0
    If ((Local0 == 0xFFFFFFFF) || (Local0 & 0x40000)) { Return (ZBAD (10)) }
    ZSTG = 4
    While (ZLCN < 21) {
        If (!ZBUS (Zero)) { Return (ZBAD (11)) }
        ZL23 = X01E; ZLCN++
        If (ZL23 == 0xFFFFFFFF) { Return (ZBAD (12)) }
        If ((ZL23 & 31) == 0x15) { Break }
        If (ZLCN < 21) { Sleep (One) }
    }
    If ((ZL23 & 31) != 0x15) {
        If (!ZBUS (Zero)) { Return (ZBAD (11)) }
        If (!TSET (6, 0x11, 0x10)) { Return (ZBAD (8)) }
        If (!ZPAD (4, One)) { Return (ZBAD (8)) }
        If ((ZREQ != One) || ZXMT) { Return (ZBAD (8)) }
        ZREQ = Zero
        If (ZREQ) { Return (ZBAD (8)) }
        Return (ZBAD (13))
    }
    ZSTG = 5
    If (!ZCHK ()) { Return (ZBAD (14)) }
    If (!ZBUS (Zero)) { Return (ZBAD (14)) }
    Local0 = X01E
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 31) != 0x15)) { Return (ZBAD (14)) }
    If (!TREV (1)) { Return (ZBAD (15)) }
    ZSTG = 6
    If (!ZPAD (Zero, One)) { Return (ZBAD (16)) }
    If ((TOWN != 0x0BFFFFFD) || (ZREQ != One) || ZXMT) { Return (ZBAD (16)) }
    If (!TREV (27)) { Return (ZBAD (17)) }
    ZSTG = 7
    If (!ZPAD (Zero, Zero)) { Return (ZBAD (18)) }
    If ((ZREQ != One) || ZXMT) { Return (ZBAD (18)) }
    // Slot 6 still owns the mode word; its original value is restored by TREV(6).
    ZREQ = Zero
    If (ZREQ) { Return (ZBAD (18)) }
    Local0 = Zero
    While (Local0 < 40) {
        If (!ZPAD (Zero, Zero)) { Return (ZBAD (18)) }
        ZEND = X01E
        If (ZEND == 0xFFFFFFFF) { Return (ZBAD (19)) }
        Local1 = ZEND & 31
        If (!Local1 || (Local1 == 0x15)) { Break }
        Sleep (One); Local0++
    }
    ZENA = X018
    If ((Local0 == 40) || ZENA) { Return (ZBAD (20)) }
    ZSTG = 8
    Return (One)
}
// The raw cold value zero is the original rule. A retained 0x15 additionally
// requires an isolated port and a matching orderly-exit receipt, including
// when the immediately following token reacquires the already-powered clocks.
Method (ZCLD, 1, NotSerialized) {
    If (Arg0 == 0xFFFFFFFF) { Return (Zero) }
    If (!(Arg0 & 31)) { Return (One) }
    If (((Arg0 & 31) != 0x15) || !ZTOK || ZERR || (ZSTG != 8) ||
        (ZL23 == 0xFFFFFFFF) || ((ZL23 & 31) != 0x15) || ZENA) { Return (Zero) }
    If ((DSTA == 3) && (ZTOK == DTOK) && (YWHO == 3) && (YTOK == DTOK)) { Return (One) }
    Return ((DSTA == One) && (ZTOK == RTOK) && (ZTOK == DLAS) && (RWHO == 3) &&
            (RFLG == 31) && (RBAK == 0x03FFFFFF) && (DTOK == (ZTOK + One)))
}

Method (DCOL, 0, NotSerialized) {
    If (!DISO ()) { Return (Zero) }
    If (!DCLK ()) { Return (Zero) }
    Local0 = X01E
    DIEN = LMSK ()
    Return ((!DIEN) && (X018 == Zero) && (DBUS == Zero) &&
            ZCLD (Local0))
}
Method (DSNP, 2, NotSerialized) {
    // Capture a whole stage before writing it. Later stages require powered clocks.
    Local0 = Arg0
    While (Local0 < Arg1) {
        DIDX = Local0
        If (Local0 >= 19) { If (!DCLK ()) { DCON = One; Return (Zero) } }
        Local1 = DRED (Local0); Local2 = DerefOf (DMSK[Local0])
        If (Local1 == 0xFFFFFFFF) { Return (Zero) }
        Local1 &= Local2
        If (Local1 != DEXP (Local0)) {
            If ((Local0 != 23) || Local1) { Return (Zero) }
        }
        DSAV[Local0] = Local1
        DOLD |= (One << Local0)
        Local0++
    }
    Return (One)
}
Method (DARM, 2, NotSerialized) {
    Local0 = Arg0
    While (Local0 < Arg1) {
        DIDX = Local0
        If (Local0 >= 19) { If (!DCLK ()) { DCON = One; Return (Zero) } }
        Local1 = DRED (Local0); Local2 = DerefOf (DMSK[Local0])
        Local3 = DerefOf (DSAV[Local0]); Local4 = DerefOf (DVAL[Local0])
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != Local3) || !DISO ()) {
            DCON = One; Return (Zero)
        }
        If (Local0 == 25) {
            If (!DCOL ()) { DCON = One; Return (Zero) }
        }
        If (Local3 != Local4) {
            DWRT (Local0, ((Local1 & ~Local2) | Local4))
            Local1 = DRED (Local0)
            If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != Local4)) {
                If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != Local3)) { DCON = One }
                Return (Zero)
            }
            DCHG |= (One << Local0)
        }
        DDEP = (Local0 + One); DNEW |= (One << Local0)
        Local0++
    }
    Return (One)
}
Method (DHLD, 0, NotSerialized) {
    If (!DISO ()) { Return (Zero) }
    Local0 = Zero
    While (Local0 < DDEP) {
        DIDX = Local0
        Local1 = DRED (Local0)
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & DerefOf (DMSK[Local0])) != DerefOf (DVAL[Local0]))) { Return (Zero) }
        Local0++
    }
    Return (One)
}
Method (DDBI, 0, NotSerialized) {
    // Same down-link DBI access order as the N976N WIFI2/FIX1 probe.
    // The only writable DBI register here is the viewport selector. Snapshot
    // and return the exact selector, and never touch any route or command.
    If (DDEP != 26) { Return (Zero) }
    If (!DHLD ()) { Return (Zero) }
    If (!DCOL ()) { Return (Zero) }
    DRCO = RCMD
    If (DRCO & 7) { Return (Zero) }
    Local0 = BSEL
    If (Local0 > One) { Return (Zero) }
    If (DVPT == 0xFFFFFFFF) { DVPT = Local0 }
    If (DVPT != Local0) { Return (Zero) }
    BSEL = 0xFF
    Local1 = BSEL
    If ((Local1 < One) || (Local1 > 255)) { Return (Zero) }
    Local2 = Zero; Local4 = Local1; Local6 = Zero
    While (Local2 < 2) {
        Local3 = Zero
        While (Local3 <= Local1) {
            If (!DCOL ()) { Return (Zero) }
            If (BSEL != Local4) { Return (Zero) }
            Local4 = ((Local2 << 31) | Local3)
            BSEL = Local4
            If (BSEL != Local4) { Return (Zero) }
            If (TCTL & 0x80000000) { Local6 = One; Break }
            Local3++
        }
        If (Local6) { Break }
        Local2++
    }
    If (!DCOL ()) { Return (Zero) }
    If (BSEL != Local4) { Return (Zero) }
    BSEL = Local0
    If ((BSEL != Local0) || Local6 || (RCMD & 7) || !DCOL ()) { Return (Zero) }
    DWIN = ((Local1 + One) << One)
    Return (One)
}
Method (DUND, 0, NotSerialized) {
    // Preflight all *acquired* bits before compensation. Once core reset is
    // asserted, no more DBI access; after each gate restore use only earlier
    // clock registers and always-on GPIO latches.
    If (!DHLD ()) { DCON = One; Return (Zero) }
    While (DDEP) {
        Local0 = (DDEP - One); DIDX = Local0
        If (Local0 >= 19) { If (!DCLK ()) { DCON = One; Return (Zero) } }
        Local1 = DRED (Local0); Local2 = DerefOf (DMSK[Local0])
        Local3 = DerefOf (DSAV[Local0]); Local4 = DerefOf (DVAL[Local0])
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != Local4) || !DISO ()) { DCON = One; Return (Zero) }
        If (Local3 != Local4) {
            DWRT (Local0, ((Local1 & ~Local2) | Local3))
            Local1 = DRED (Local0)
        }
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != Local3)) { DCON = One; Return (Zero) }
        DBAK |= (One << Local0); DDEP = Local0
    }
    Return (DISO ())
}
Method (DREQ, 0, NotSerialized) {
    DERR = 0x10
    If ((WENA != One) || (WSTA != 4) || (WRSL != 3) || WSTP ||
        (BRST != One) || (BCLN != One) || BEXT || CCON || COWN ||
        BMEM || BCFG || BECE || BRCE || BEPW || BWRN || (BECM != Zero) || (BRCM != Zero) ||
        (CQNM != 6) || IEPL || IELV || IESP || (JGET (0) != Zero) || (JGET (8) != Zero)) { Return (Zero) }
    DECO = BECM
    DERR = 0x11
    If (!DISO ()) { Return (Zero) }
    If (!DSNP (Zero, 19)) { Return (Zero) }
    DERR = 0x12
    If (!DARM (Zero, 19)) { Return (Zero) }
    Stall (10)
    DERR = 0x13
    If (!DCOL ()) { DCON = One; Return (Zero) }
    If (!DSNP (19, 26)) { DCON = One; Return (Zero) }
    DERR = 0x14
    If (!DARM (19, 26)) { Return (Zero) }
    DERR = 0x15
    If (!DDBI ()) { DCON = One; Return (Zero) }
    Return (One)
}
OperationRegion (U000, SystemMemory, 0x13ed00f4, 4)
Field (U000, DWordAcc, NoLock, Preserve) { M000, 32 }
OperationRegion (U001, SystemMemory, 0x13ed02c8, 4)
Field (U001, DWordAcc, NoLock, Preserve) { M001, 32 }
OperationRegion (U002, SystemMemory, 0x13ed0288, 4)
Field (U002, DWordAcc, NoLock, Preserve) { M002, 32 }
OperationRegion (U003, SystemMemory, 0x13ed0290, 4)
Field (U003, DWordAcc, NoLock, Preserve) { M003, 32 }
OperationRegion (U004, SystemMemory, 0x13ed028c, 4)
Field (U004, DWordAcc, NoLock, Preserve) { M004, 32 }
OperationRegion (U005, SystemMemory, 0x13ee00f8, 4)
Field (U005, DWordAcc, NoLock, Preserve) { M005, 32 }
OperationRegion (U006, SystemMemory, 0x13ee000c, 4)
Field (U006, DWordAcc, NoLock, Preserve) { M006, 32 }
OperationRegion (U007, SystemMemory, 0x13ee00d0, 4)
Field (U007, DWordAcc, NoLock, Preserve) { M007, 32 }
OperationRegion (U008, SystemMemory, 0x13ed0018, 4)
Field (U008, DWordAcc, NoLock, Preserve) { M008, 32 }
OperationRegion (U009, SystemMemory, 0x13f00710, 4)
Field (U009, DWordAcc, NoLock, Preserve) { M009, 32 }
OperationRegion (U00A, SystemMemory, 0x13f0080c, 4)
Field (U00A, DWordAcc, NoLock, Preserve) { M00A, 32 }
OperationRegion (U00B, SystemMemory, 0x13f00b40, 4)
Field (U00B, DWordAcc, NoLock, Preserve) { M00B, 32 }
OperationRegion (U00C, SystemMemory, 0x13f00080, 2)
Field (U00C, WordAcc, NoLock, Preserve) { M00C, 16 }
OperationRegion (U00D, SystemMemory, 0x13f000a0, 2)
Field (U00D, WordAcc, NoLock, Preserve) { M00D, 16 }
OperationRegion (U00E, SystemMemory, 0x13f0000c, 4)
Field (U00E, DWordAcc, NoLock, Preserve) { M00E, 32 }
OperationRegion (U00F, SystemMemory, 0x13f00070, 4)
Field (U00F, DWordAcc, NoLock, Preserve) { M00F, 32 }
OperationRegion (U010, SystemMemory, 0x13ed0030, 4)
Field (U010, DWordAcc, NoLock, Preserve) { M010, 32 }
OperationRegion (U011, SystemMemory, 0x13ed0038, 4)
Field (U011, DWordAcc, NoLock, Preserve) { M011, 32 }
Name (TMSK, Package (28) {0x20, 0x4, 0xffffffff, 0x2, 0xfe, 0x1000, 0x11, 0xffffffff, 0xfff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x12, 0xc0, 0x2, 0x3f0000, 0x1f00, 0xffffff, 0xffffffff, 0x3, 0xf, 0x1f, 0x20000, 0x8, 0xffffffff})
Name (TSAV, Package (28) {Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero})
Name (TLST, Package (28) {Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero, Zero})
Method (TRED, 1, NotSerialized) {
 If (Arg0 == 0) { Return (X001) }
 If (Arg0 == 1) { Return (X000) }
 If (Arg0 == 2) { Return (X019) }
 If (Arg0 == 3) { Return (X016) }
 If (Arg0 == 4) { Return (X017) }
 If (Arg0 == 5) { Return (X017) }
 If (Arg0 == 6) { Return (M000) }
 If (Arg0 == 7) { Return (RMAN) }
 If (Arg0 == 8) { Return (M001) }
 If (Arg0 == 9) { Return (M002) }
 If (Arg0 == 10) { Return (M003) }
 If (Arg0 == 11) { Return (M004) }
 If (Arg0 == 12) { Return (M005) }
 If (Arg0 == 13) { Return (X01C) }
 If (Arg0 == 14) { Return (X01D) }
 If (Arg0 == 15) { Return (M006) }
 If (Arg0 == 16) { Return (M007) }
 If (Arg0 == 17) { Return (M008) }
 If (Arg0 == 18) { Return (M009) }
 If (Arg0 == 19) { Return (M00A) }
 If (Arg0 == 20) { Return (RBUS) }
 If (Arg0 == 21) { Return (M00B) }
 If (Arg0 == 22) { Return (M00C) }
 If (Arg0 == 23) { Return (M00D) }
 If (Arg0 == 24) { Return (RTOC) }
 If (Arg0 == 25) { Return (M00A) }
 If (Arg0 == 26) { Return (X015) }
 If (Arg0 == 27) { Return (X018) }
 Return (0xFFFFFFFF) }
Method (TWRT, 2, NotSerialized) {
 If (Arg0 == 0) { X001 = Arg1; Return (One) }
 If (Arg0 == 1) { X000 = Arg1; Return (One) }
 If (Arg0 == 2) { X019 = Arg1; Return (One) }
 If (Arg0 == 3) { X016 = Arg1; Return (One) }
 If (Arg0 == 4) { X017 = Arg1; Return (One) }
 If (Arg0 == 5) { X017 = Arg1; Return (One) }
 If (Arg0 == 6) { M000 = Arg1; Return (One) }
 If (Arg0 == 7) { RMAN = Arg1; Return (One) }
 If (Arg0 == 8) { M001 = Arg1; Return (One) }
 If (Arg0 == 9) { M002 = Arg1; Return (One) }
 If (Arg0 == 10) { M003 = Arg1; Return (One) }
 If (Arg0 == 11) { M004 = Arg1; Return (One) }
 If (Arg0 == 12) { M005 = Arg1; Return (One) }
 If (Arg0 == 13) { X01C = Arg1; Return (One) }
 If (Arg0 == 14) { X01D = Arg1; Return (One) }
 If (Arg0 == 15) { M006 = Arg1; Return (One) }
 If (Arg0 == 16) { M007 = Arg1; Return (One) }
 If (Arg0 == 17) { M008 = Arg1; Return (One) }
 If (Arg0 == 18) { M009 = Arg1; Return (One) }
 If (Arg0 == 19) { M00A = Arg1; Return (One) }
 If (Arg0 == 20) { RBUS = Arg1; Return (One) }
 If (Arg0 == 21) { M00B = Arg1; Return (One) }
 If (Arg0 == 22) { M00C = Arg1; Return (One) }
 If (Arg0 == 23) { M00D = Arg1; Return (One) }
 If (Arg0 == 24) { RTOC = Arg1; Return (One) }
 If (Arg0 == 25) { M00A = Arg1; Return (One) }
 If (Arg0 == 26) { X015 = Arg1; Return (One) }
 If (Arg0 == 27) { X018 = Arg1; Return (One) }
 Return (0xFFFFFFFF) }
OperationRegion (UCAL, SystemMemory, 0x13EF0000, 0x200)
Field (UCAL, DWordAcc, NoLock, Preserve) {Y000, 32, Y001, 32, Y002, 32, Y003, 32, Y004, 32, Y005, 32, Y006, 32, Y007, 32, Y008, 32, Y009, 32, Y00A, 32, Y00B, 32, Y00C, 32, Y00D, 32, Y00E, 32, Y00F, 32, Y010, 32, Y011, 32, Y012, 32, Y013, 32, Y014, 32, Y015, 32, Y016, 32, Y017, 32, Y018, 32, Y019, 32, Y01A, 32, Y01B, 32, Y01C, 32, Y01D, 32, Y01E, 32, Y01F, 32, Y020, 32, Y021, 32, Y022, 32, Y023, 32, Y024, 32, Y025, 32, Y026, 32, Y027, 32, Y028, 32, Y029, 32, Y02A, 32, Y02B, 32, Y02C, 32, Y02D, 32, Y02E, 32, Y02F, 32, Y030, 32, Y031, 32, Y032, 32, Y033, 32, Y034, 32, Y035, 32, Y036, 32, Y037, 32, Y038, 32, Y039, 32, Y03A, 32, Y03B, 32, Y03C, 32, Y03D, 32, Y03E, 32, Y03F, 32, Y040, 32, Y041, 32, Y042, 32, Y043, 32, Y044, 32, Y045, 32, Y046, 32, Y047, 32, Y048, 32, Y049, 32, Y04A, 32, Y04B, 32, Y04C, 32, Y04D, 32, Y04E, 32, Y04F, 32, Y050, 32, Y051, 32, Y052, 32, Y053, 32, Y054, 32, Y055, 32, Y056, 32, Y057, 32, Y058, 32, Y059, 32, Y05A, 32, Y05B, 32, Y05C, 32, Y05D, 32, Y05E, 32, Y05F, 32, Y060, 32, Y061, 32, Y062, 32, Y063, 32, Y064, 32, Y065, 32, Y066, 32, Y067, 32, Y068, 32, Y069, 32, Y06A, 32, Y06B, 32, Y06C, 32, Y06D, 32, Y06E, 32, Y06F, 32, Y070, 32, Y071, 32, Y072, 32, Y073, 32, Y074, 32, Y075, 32, Y076, 32, Y077, 32, Y078, 32, Y079, 32, Y07A, 32, Y07B, 32, Y07C, 32, Y07D, 32, Y07E, 32, Y07F, 32}
Method (TCAL, 0, NotSerialized) {
 Y000 = 0x1
 Y001 = 0xe1
 Y002 = 0x5
 Y003 = 0x0
 Y004 = 0x88
 Y005 = 0x88
 Y006 = 0x88
 Y007 = 0xc
 Y008 = 0x61
 Y009 = 0x45
 Y00A = 0x65
 Y00B = 0x24
 Y00C = 0x33
 Y00D = 0x18
 Y00E = 0xe3
 Y00F = 0xfc
 Y010 = 0xd8
 Y011 = 0x5
 Y012 = 0xe6
 Y013 = 0x80
 Y014 = 0x0
 Y015 = 0x0
 Y016 = 0x0
 Y017 = 0x0
 Y018 = 0x60
 Y019 = 0x11
 Y01A = 0x0
 Y01B = 0xa0
 Y01C = 0x5
 Y01D = 0x4
 Y01E = 0x18
 Y01F = 0x88
 Y020 = 0xc0
 Y021 = 0xff
 Y022 = 0x9b
 Y023 = 0x52
 Y024 = 0x22
 Y025 = 0x30
 Y026 = 0x4f
 Y027 = 0xdc
 Y028 = 0x40
 Y029 = 0x0
 Y02A = 0x0
 Y02B = 0x0
 Y02C = 0x0
 Y02D = 0xff
 Y02E = 0x0
 Y02F = 0x80
 Y030 = 0x31
 Y031 = 0x40
 Y032 = 0x37
 Y033 = 0x99
 Y034 = 0x85
 Y035 = 0x0
 Y036 = 0xc0
 Y037 = 0xff
 Y038 = 0xff
 Y039 = 0x3f
 Y03A = 0x8c
 Y03B = 0xc8
 Y03C = 0x2
 Y03D = 0x1
 Y03E = 0x88
 Y03F = 0x80
 Y040 = 0x6
 Y041 = 0x90
 Y042 = 0x6c
 Y043 = 0x66
 Y044 = 0x9
 Y045 = 0x61
 Y046 = 0x42
 Y047 = 0x44
 Y048 = 0xc6
 Y049 = 0x50
 Y04A = 0xa
 Y04B = 0x33
 Y04C = 0x58
 Y04D = 0xe7
 Y04E = 0x20
 Y04F = 0x22
 Y050 = 0x80
 Y051 = 0x38
 Y052 = 0x5
 Y053 = 0x85
 Y054 = 0x0
 Y055 = 0x0
 Y056 = 0x0
 Y057 = 0x7e
 Y058 = 0x0
 Y059 = 0x0
 Y05A = 0x55
 Y05B = 0x15
 Y05C = 0xac
 Y05D = 0xaa
 Y05E = 0x3e
 Y05F = 0x0
 Y060 = 0x0
 Y061 = 0x0
 Y062 = 0x20
 Y063 = 0x3f
 Y064 = 0x0
 Y065 = 0x3
 Y066 = 0x1
 Y067 = 0x0
 Y068 = 0xff
 Y069 = 0xff
 Y06A = 0xff
 Y06B = 0xff
 Y06C = 0xff
 Y06D = 0xff
 Y06E = 0xff
 Y06F = 0xff
 Y070 = 0x0
 Y071 = 0x0
 Y072 = 0x0
 Y073 = 0x0
 Y074 = 0x0
 Y075 = 0x0
 Y076 = 0x0
 Y077 = 0x40
 Y078 = 0x5
 Y079 = 0x85
 Y07A = 0xff
 Y07B = 0x0
 Y07C = 0x0
 Y07D = 0x0
 Y07E = 0x0
 Y07F = 0x0
}
Name (LPHZ, Zero)
Name (LBAR, Zero)
Name (LEXT, Zero)
Name (LSAV, Zero)
Name (LVPT, Zero)
Name (LRCM, Zero)
Name (LECM, Zero)
Name (K117, Zero)
Name (K118, Zero)
Name (K119, Zero)
Name (K11A, Zero)
Name (K11B, Zero)
Name (K11C, Zero)
Name (LCFG, Zero)
Name (LMEM, Zero)
Name (K11F, Zero)
Name (K120, Zero)
Name (K121, Zero)
Name (K122, Zero)
Name (LRDS, Zero)
Name (LCHP, Zero)
Name (LOBS, Zero)
Name (K126, Zero)
Name (K127, Zero)
Name (K128, Package (7) {0,0,0,0,0,0,0})
Name (K129, Package (7) {0,0,0,0,0,0,0})
Method (LLOC, 0, NotSerialized) {
 If ((WENA != One) || ((WSTA != 4) || !DTOK || !DDEP || ((DSTA != One) && (DSTA != 2) && (DSTA != 3)))) { Return (Zero) }
 Local0 = X001; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != 0x20)) { Return (Zero) }
 Local0 = X000; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != 0x4)) { Return (Zero) }
 Local0 = X008; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X009; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00A; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00B; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00C; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00D; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00E; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != 0x300000)) { Return (Zero) }
 Local0 = X00F; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X010; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X011; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X012; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X013; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != 0x3)) { Return (Zero) }
 Local0 = X014; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1) != 0x1)) { Return (Zero) }
 Local0 = X015; If ((Local0 == 0xFFFFFFFF) || (Local0 & 8)) { Return (Zero) };
 Local0 = X002; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF) != JGET (20))) { Return (Zero) }
 Local0 = X003; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (28))) { Return (Zero) }
 Local0 = X004; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (36))) { Return (Zero) }
 Local0 = X005; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (44))) { Return (Zero) }
 Local0 = X006; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (52))) { Return (Zero) }
 Local0 = X007; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (60))) { Return (Zero) }
 Local0 = X016; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x2) != JGET (180))) { Return (Zero) }
 Local0 = X017; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFE) != JGET (188))) { Return (Zero) }
 Local0 = X017; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1000) != JGET (196))) { Return (Zero) }
 If (LMSK ()) { Return (Zero) }; Local0 = X01E; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 31) != 0x11) || (X018 != One) || (X019 != One)) { Return (Zero) }; Return (One) }
Method (LPRE, 0, NotSerialized) {
        If (!LLOC ()) { Return (Zero) }
        Local0 = X01E
        Local1 = X01F
        Local2 = X021
        Local3 = RERR
        Return ((Local0 != 0xFFFFFFFF) && ((Local0 & 0x1F) == 0x11) &&
                (Local1 != 0xFFFFFFFF) && (((Local1 >> 16) & 0xBFF) == 0x11) &&
                (Local2 != 0xFFFFFFFF) && (((Local2 & 0x100000) == 0) || (Local1 & 0x20000000)) &&
                (RMAN == 2) && (X018 == One) && (X019 == One) &&
                ((RCMD & 0x0140) == 0) && ((RDCT & 0x000F) == 0) && ((RRCT & 7) == 0) &&
                (Local3 == Zero) && (RVER == Zero) && ((X020 & 0xF9000000) == Zero) && ((RAER & 0xFFFF) == One) && ((RAER & 0xF0000) != Zero) && (RAUE == Zero) && (RACE == Zero) && ((RAEC & 7) == Zero) && ((RAES & 0x7F) == Zero) && ((RDSR & 0xF000F) == Zero) && ((RTOC & 0x1F) == 0) &&
                ((RBUS & 0xFFFFFF) == 0x010100))
    }
Method (LVIE, 1, NotSerialized) {
        If ((WENA != One) || ((WSTA != 4) || !DTOK || !DDEP || ((DSTA != One) && (DSTA != 2) && (DSTA != 3)))) { Return (Zero) }
        If (!LLOC ()) { Return (Zero) }; If (BSEL != LVPT) { LEXT = One; Return (Zero) }
        If (LVPT == Arg0) { Return (One) }
        BSEL = Arg0
        If (BSEL != Arg0) { Return (Zero) }
        LVPT = Arg0
        Return (One)
    }
Method (K103, 0, NotSerialized) {
 If (!LVIE (0)) { Return (Zero) }; If (TCTL != Zero) { LEXT = One; Return (Zero) }
 K129[0] = TYP0
 If (DerefOf (K129[0]) == 0xFFFFFFFF) { Return (Zero) }
 K129[1] = TLO0
 If (DerefOf (K129[1]) == 0xFFFFFFFF) { Return (Zero) }
 K129[2] = THI0
 If (DerefOf (K129[2]) == 0xFFFFFFFF) { Return (Zero) }
 K129[3] = TLIM
 If (DerefOf (K129[3]) == 0xFFFFFFFF) { Return (Zero) }
 K129[4] = TLO1
 If (DerefOf (K129[4]) == 0xFFFFFFFF) { Return (Zero) }
 K129[5] = THI1
 If (DerefOf (K129[5]) == 0xFFFFFFFF) { Return (Zero) }
 K129[6] = TCTL
 If (DerefOf (K129[6]) == 0xFFFFFFFF) { Return (Zero) }
 LMEM = One
 LMEM = 2; TYP0 = 0x0; If (TYP0 != 0x0) { Return (Zero) }
 LMEM = 3; TLO0 = 0x14000000; If (TLO0 != 0x14000000) { Return (Zero) }
 LMEM = 4; THI0 = 0x0; If (THI0 != 0x0) { Return (Zero) }
 LMEM = 5; TLIM = 0x14404FFF; If (TLIM != 0x14404FFF) { Return (Zero) }
 LMEM = 6; TLO1 = 0x14000000; If (TLO1 != 0x14000000) { Return (Zero) }
 LMEM = 7; THI1 = 0x0; If (THI1 != 0x0) { Return (Zero) }
 LMEM = 8; TCTL = 0x80000000; If (TCTL != 0x80000000) { Return (Zero) }
 Return (One) }
Method (K104, 0, NotSerialized) {
 If (LMEM != 8) { Return (Zero) }; If (!LVIE (0)) { Return (Zero) }
 Return ((TYP0 == 0x0) && (TLO0 == 0x14000000) && (THI0 == 0x0) && (TLIM == 0x14404FFF) && (TLO1 == 0x14000000) && (THI1 == 0x0) && (TCTL == 0x80000000)) }
Method (K105, 0, NotSerialized) {
 If (!LMEM) { Return (One) }
 If (!LVIE (0)) { Return (Zero) }
 Local0 = TYP0
 If ((Local0 != DerefOf (K129[0])) && ((LMEM < 2) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TLO0
 If ((Local0 != DerefOf (K129[1])) && ((LMEM < 3) || (Local0 != 0x14000000))) { Return (Zero) }
 Local0 = THI0
 If ((Local0 != DerefOf (K129[2])) && ((LMEM < 4) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TLIM
 If ((Local0 != DerefOf (K129[3])) && ((LMEM < 5) || (Local0 != 0x14404FFF))) { Return (Zero) }
 Local0 = TLO1
 If ((Local0 != DerefOf (K129[4])) && ((LMEM < 6) || (Local0 != 0x14000000))) { Return (Zero) }
 Local0 = THI1
 If ((Local0 != DerefOf (K129[5])) && ((LMEM < 7) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TCTL
 If ((Local0 != DerefOf (K129[6])) && ((LMEM < 8) || (Local0 != 0x80000000))) { Return (Zero) }
 If (LMEM >= 8) { TCTL = DerefOf (K129[6]); If (TCTL != DerefOf (K129[6])) { Return (Zero) } }
 If (LMEM >= 7) { THI1 = DerefOf (K129[5]); If (THI1 != DerefOf (K129[5])) { Return (Zero) } }
 If (LMEM >= 6) { TLO1 = DerefOf (K129[4]); If (TLO1 != DerefOf (K129[4])) { Return (Zero) } }
 If (LMEM >= 5) { TLIM = DerefOf (K129[3]); If (TLIM != DerefOf (K129[3])) { Return (Zero) } }
 If (LMEM >= 4) { THI0 = DerefOf (K129[2]); If (THI0 != DerefOf (K129[2])) { Return (Zero) } }
 If (LMEM >= 3) { TLO0 = DerefOf (K129[1]); If (TLO0 != DerefOf (K129[1])) { Return (Zero) } }
 If (LMEM >= 2) { TYP0 = DerefOf (K129[0]); If (TYP0 != DerefOf (K129[0])) { Return (Zero) } }
 LMEM = Zero; Return (One) }
Method (LOCF, 0, NotSerialized) {
 If (!LVIE (1)) { Return (Zero) }; If (TCTL != Zero) { LEXT = One; Return (Zero) }
 K128[0] = TYP0
 If (DerefOf (K128[0]) == 0xFFFFFFFF) { Return (Zero) }
 K128[1] = TLO0
 If (DerefOf (K128[1]) == 0xFFFFFFFF) { Return (Zero) }
 K128[2] = THI0
 If (DerefOf (K128[2]) == 0xFFFFFFFF) { Return (Zero) }
 K128[3] = TLIM
 If (DerefOf (K128[3]) == 0xFFFFFFFF) { Return (Zero) }
 K128[4] = TLO1
 If (DerefOf (K128[4]) == 0xFFFFFFFF) { Return (Zero) }
 K128[5] = THI1
 If (DerefOf (K128[5]) == 0xFFFFFFFF) { Return (Zero) }
 K128[6] = TCTL
 If (DerefOf (K128[6]) == 0xFFFFFFFF) { Return (Zero) }
 LCFG = One
 LCFG = 2; TYP0 = 0x4; If (TYP0 != 0x4) { Return (Zero) }
 LCFG = 3; TLO0 = 0x14FFE000; If (TLO0 != 0x14FFE000) { Return (Zero) }
 LCFG = 4; THI0 = 0x0; If (THI0 != 0x0) { Return (Zero) }
 LCFG = 5; TLIM = 0x14FFEFFF; If (TLIM != 0x14FFEFFF) { Return (Zero) }
 LCFG = 6; TLO1 = 0x1000000; If (TLO1 != 0x1000000) { Return (Zero) }
 LCFG = 7; THI1 = 0x0; If (THI1 != 0x0) { Return (Zero) }
 LCFG = 8; TCTL = 0x80000000; If (TCTL != 0x80000000) { Return (Zero) }
 Return (One) }
Method (K107, 0, NotSerialized) {
 If (LCFG != 8) { Return (Zero) }; If (!LVIE (1)) { Return (Zero) }
 Return ((TYP0 == 0x4) && (TLO0 == 0x14FFE000) && (THI0 == 0x0) && (TLIM == 0x14FFEFFF) && (TLO1 == 0x1000000) && (THI1 == 0x0) && (TCTL == 0x80000000)) }
Method (LCCF, 0, NotSerialized) {
 If (!LCFG) { Return (One) }
 If (!LVIE (1)) { Return (Zero) }
 Local0 = TYP0
 If ((Local0 != DerefOf (K128[0])) && ((LCFG < 2) || (Local0 != 0x4))) { Return (Zero) }
 Local0 = TLO0
 If ((Local0 != DerefOf (K128[1])) && ((LCFG < 3) || (Local0 != 0x14FFE000))) { Return (Zero) }
 Local0 = THI0
 If ((Local0 != DerefOf (K128[2])) && ((LCFG < 4) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TLIM
 If ((Local0 != DerefOf (K128[3])) && ((LCFG < 5) || (Local0 != 0x14FFEFFF))) { Return (Zero) }
 Local0 = TLO1
 If ((Local0 != DerefOf (K128[4])) && ((LCFG < 6) || (Local0 != 0x1000000))) { Return (Zero) }
 Local0 = THI1
 If ((Local0 != DerefOf (K128[5])) && ((LCFG < 7) || (Local0 != 0x0))) { Return (Zero) }
 Local0 = TCTL
 If ((Local0 != DerefOf (K128[6])) && ((LCFG < 8) || (Local0 != 0x80000000))) { Return (Zero) }
 If (LCFG >= 8) { TCTL = DerefOf (K128[6]); If (TCTL != DerefOf (K128[6])) { Return (Zero) } }
 If (LCFG >= 7) { THI1 = DerefOf (K128[5]); If (THI1 != DerefOf (K128[5])) { Return (Zero) } }
 If (LCFG >= 6) { TLO1 = DerefOf (K128[4]); If (TLO1 != DerefOf (K128[4])) { Return (Zero) } }
 If (LCFG >= 5) { TLIM = DerefOf (K128[3]); If (TLIM != DerefOf (K128[3])) { Return (Zero) } }
 If (LCFG >= 4) { THI0 = DerefOf (K128[2]); If (THI0 != DerefOf (K128[2])) { Return (Zero) } }
 If (LCFG >= 3) { TLO0 = DerefOf (K128[1]); If (TLO0 != DerefOf (K128[1])) { Return (Zero) } }
 If (LCFG >= 2) { TYP0 = DerefOf (K128[0]); If (TYP0 != DerefOf (K128[0])) { Return (Zero) } }
 LCFG = Zero; Return (One) }
Method (LCOK, 0, NotSerialized) {
        If (!LPRE ()) { Return (Zero) }; If (!K107 ()) { Return (Zero) }; Return (RCMD == (LRCM | K117))
    }
Method (LEOW, 0, NotSerialized) {
        If (!LCOK ()) { Return (Zero) }
        If (EVID != 0x447514E4) { Return (Zero) }
        If (!LCOK ()) { Return (Zero) }; If (ECMD != (LECM | K118)) { Return (Zero) }
        Return (One)
    }
// Snapshot of this D0 acquisition, before the original LCLR/LWND closure.
// X86-style BAR numbering: resource 2 is the Broadcom TCM BAR1.
Name (UVSN, One)
Name (UTOK, Zero)
Name (USTG, Zero)
Name (UBOW, Zero)
Name (USOW, Zero)
Name (USAV, Zero)
Name (UCUR, Zero)
Name (UTCM, Zero)
Name (UERP, Zero)
Name (UROM, Buffer (0xE00) {})
Name (UCNT, Zero)
Name (UEND, Zero)
Name (UCLS, Zero)
OperationRegion (UCFG, SystemMemory, 0x14FFE084, 4)
Field (UCFG, DWordAcc, NoLock, Preserve) { UBCG, 32 }
OperationRegion (UCCR, SystemMemory, 0x144040FC, 4)
Field (UCCR, DWordAcc, NoLock, Preserve) { UCPR, 32 }
OperationRegion (ULST, SystemMemory, 0x142FFFFC, 4)
Field (ULST, DWordAcc, NoLock, Preserve) { URAM, 32 }

Method (UOWN, 0, NotSerialized) {
    If (!DTOK || (UTOK != DTOK)) { Return (Zero) }; If (!K104 ()) { Return (Zero) }; If (!LEOW ()) { Return (Zero) }
    Return ((K117 == 2) && (K118 == 2) && (RWIN == 0x14401400) &&
        (EB00 == 0x14400004) && !EB01 && (EB02 == 0x14000004) && !EB03)
}
Method (USEL, 1, NotSerialized) {
    If (!UOWN ()) { Return (Zero) }
    If (CWND != UCUR) { LEXT = One; Return (Zero) }
    If (Arg0 == UCUR) { Return (One) }
    USOW = One
    CWND = Arg0
    If (!UOWN ()) { Return (Zero) }
    Local0 = CWND
    If (Local0 != Arg0) {
        If (Local0 != UCUR) { LEXT = One }
        Return (Zero)
    }
    UCUR = Arg0
    Return (One)
}
// Read the ROM in descriptor order. The upper 0x200 bytes of a core page
// contain control registers. Stop before that area and on the end marker.
Method (UWRD, 1, Serialized) {
    If (Arg0 >= 0x380) { Return (Ones) }; If (!UOWN ()) { Return (Ones) }; If (CWND != UERP) { Return (Ones) }
    OperationRegion (UWPG, SystemMemory, 0x14404000 + (Arg0 << 2), 4)
    Field (UWPG, DWordAcc, NoLock, Preserve) { UDWR, 32 }
    Return (UDWR)
}
Method (USNP, 0, NotSerialized) {
    USTG = 2
    If (!UOWN ()) { Return }
    UTCM = UBCG
    If (UTCM) { Return }
    // BAR2 was granted under this token. No firmware or reset-alias writes.
    UEND = URAM
    If (!UOWN ()) { Return }; If (UBCG) { Return }
    USTG = 3
    USAV = CWND; UCUR = USAV
    // Eligible original selection is the earlier restored CID2 selection
    // or the reset value observed at a new device power-on.
    If (USAV && (USAV != CSAV)) { Return }
    If (!USEL (0x18000000)) { Return }
    If (!UOWN ()) { Return }; If (CWND != 0x18000000) { Return }; If (QCHP != LCHP) { Return }
    // eromptr is in ChipCommon's selected page, not in a guessed core.
    UERP = UCPR
    If (!UOWN ()) { Return }; If (CWND != 0x18000000) { Return }; If (UERP != UCPR) { Return }
    If ((UERP <= 0x18000000) || (UERP >= 0x20000000) || (UERP & 0xFFF)) { Return }
    If (!USEL (UERP)) { Return }
    USTG = 4
    // KOR12 skips invalid padding while looking for a component. Words following
    // an extended address/size descriptor are data, even when their value is 0x0F.
    // Local2: 1=address high, 2=size, 3=address high then size, 4=size high, 5=CIB.
    Local2 = Zero
    Local3 = Zero
    While (UCNT < 0x380) {
        Local0 = UWRD (UCNT)
        If (Local0 >= 0xFFFFFFFF) { Return }
        Local1 = UCNT << 2
        UROM[Local1] = Local0 & 0xFF
        UROM[Local1 + One] = (Local0 >> 8) & 0xFF
        UROM[Local1 + 2] = (Local0 >> 16) & 0xFF
        UROM[Local1 + 3] = (Local0 >> 24) & 0xFF
        UCNT++
        If (Local2 == 5) {
            If ((Local0 & 0x0F) != One) { Return }
            Local3 = One; Local2 = Zero
        } ElseIf (Local2 == 3) {
            Local2 = 2
        } ElseIf (Local2 == 2) {
            If (Local0 & 8) { Local2 = 4 } Else { Local2 = Zero }
        } ElseIf (Local2) {
            Local2 = Zero
        } ElseIf (Local0 == 0x0F) {
            If (Local3) { If (UOWN ()) { If (CWND == UERP) { USTG = 5 } } }
            Return
        } ElseIf (Local0 & One) {
            If ((Local0 & 0x0F) == One) {
                Local2 = 5
            } ElseIf (!Local3) {
                Return
            } ElseIf ((Local0 & 6) == 4) {
                If ((Local0 & 0x30) == 0x30) {
                    If (Local0 & 8) { Local2 = 3 } Else { Local2 = 2 }
                } ElseIf (Local0 & 8) { Local2 = One }
            }
        }
    }
}

// One post-training baseline per acquired D0 token. Each snapshot is retained
// until the next acquisition. No W1C takes place after the transport is opened.
Name (AKTK, Zero)
Name (AKST, Zero)  // 1 entered, 2 owners checked, 3 W1C issued, 4 accepted
Name (AKP0, 0xFFFFFFFF)
Name (AKL0, 0xFFFFFFFF)
Name (AKP1, 0xFFFFFFFF)
Name (AKL1, 0xFFFFFFFF)
Name (AKWR, Zero)
Method (AKBL, 0, NotSerialized) {
    // Only LPRB in the initial DENT calls this under DCTL serialization.
    If (!DTOK || (DSTA != One) || (AKTK == DTOK)) { Return (Zero) }
    AKTK = DTOK; AKST = One; AKWR = Zero
    AKP0 = 0xFFFFFFFF; AKL0 = 0xFFFFFFFF
    AKP1 = 0xFFFFFFFF; AKL1 = 0xFFFFFFFF
    If (FOWN || TGOW || TGIE || (JLTK != DTOK) || (JLST != 3)) { Return (Zero) }
    // LEOW includes current CFG ownership, endpoint ID, expected commands,
    // stable link and IRQ masks. At this site both commands allow MEM only.
    If ((K117 != 2) || (K118 != 2) || LRCM || LECM) { Return (Zero) }
    If (!LEOW ()) { Return (Zero) }
    AKST = 2
    AKP0 = IQF0; AKL0 = X01E
    If ((AKP0 == 0xFFFFFFFF) || ((AKL0 & 31) != 0x11)) { Return (Zero) }
    If (AKP0 & 0x40000000) {
        // Full-width ELBI W1C. Preserve INTx and PME_Turn_Off ACK events.
        IQF0 = 0x40000000
        AKWR = One; AKST = 3
    }
    AKP1 = IQF0; AKL1 = X01E
    If ((AKP1 & 0x40000000) || ((AKL1 & 31) != 0x11)) { Return (Zero) }
    AKST = 4; Return (One)
}

Method (LPRB, 0, NotSerialized) {
    If ((WENA != One) || ((WSTA != 4) || !DTOK || !DDEP || ((DSTA != One) && (DSTA != 2) && (DSTA != 3))) || LPHZ) { Return }
    If (UBOW || USOW) { LEXT = One; Return }
    If (!FOWN && !TGOW) { UTOK = DTOK; USTG = One; UCLS = Zero; UCNT = Zero; UERP = Zero; UTCM = Ones; UEND = Ones; USAV = Zero; UCUR = Zero; UROM = Buffer (0xE00) {} }
    LPHZ = One
    LBAR = One
    If (!LPRE ()) { Return }
    Local0 = BSEL
    If (Local0 > One) { LEXT = One; Return }
    LSAV = Local0
    LVPT = Local0
    LPHZ = 2
    LRCM = RCMD
    If (LRCM != Zero) { LEXT = One; Return }

    LBAR = 2
    If (!LOCF ()) { Return }; If (!LCOK ()) { Return }
    LVID = EVID; If (LVID != 0x447514E4) { LEXT = One; Return }
    If (!LCOK ()) { Return }
    LECM = ECMD
    If (LECM != Zero) { LEXT = One; Return }
    If (!LEOW ()) { Return }
    If (ECLS != 0x02800005) { LEXT = One; Return }
    If (!LEOW ()) { Return }
    If (ESUB != 0x437514E4) { LEXT = One; Return }
    If (!LEOW ()) { Return }
    If (EHDR & 0x00FF0000) { LEXT = One; Return }
    LBAR = 3
    If (!LEOW ()) { Return }; K119 = EB00
    If (!LEOW ()) { Return }; K11A = EB01
    If (!LEOW ()) { Return }; K11B = EB02
    If (!LEOW ()) { Return }; K11C = EB03
    If ((K119 != 4) || K11A || (K11B != 4) || K11C) { LEXT = One; Return }
    If (!LEOW ()) { Return }; If (EB04) { LEXT = One; Return }
    If (!LEOW ()) { Return }; If (EB05) { LEXT = One; Return }
    If (!LEOW ()) { Return }; If (EROM) { LEXT = One; Return }

    LBAR = 6
    LPHZ = 4
    If (!K103 ()) { Return }; If (!K104 ()) { Return }; If (!LEOW ()) { Return }
    K121 = RWIN
    If ((K121 != Zero) && (K121 != 0x0000FFF0)) { LEXT = One; Return }
    K11F = One
    RWIN = 0x14401400
    If (RWIN != 0x14401400) { Return }
    If (!LEOW ()) { Return }
    K120 = One
    EB00 = 0x14400004
    If (!LEOW ()) { Return }
    Local0 = EB00
    If (Local0 != 0x14400004) { Return }
    K122 = Local0 & 0xFFFFFFF0

    If (!LEOW ()) { Return }
    If ((EB00 != 0x14400004) || EB01 || (EB02 != 4) || EB03) { LEXT = One; Return }
    UBOW = One
    EB02 = 0x14000004
    If (!LEOW ()) { Return }
    Local0 = EB02
    If (Local0 != 0x14000004) {
        If (Local0 != 4) { LEXT = One }
        Return
    }
    LBAR = 7
    If (!LEOW ()) { Return }; If (EB01) { Return }
    If (!LEOW ()) { Return }; If (EB02 != 0x14000004) { Return }
    If (!LEOW ()) { Return }; If (EB03) { Return }
    If (!K104 ()) { Return }; If (!LEOW ()) { Return }; If (RWIN != 0x14401400) { Return }
    K118 = 2
    ECMD = 2
    If (!LEOW ()) { Return }
    K117 = 2
    RCMD = 2
    If (!LEOW ()) { Return }; If (EB00 != 0x14400004) { Return }
    If (!LEOW ()) { Return }; If (EB01) { Return }
    If (!LEOW ()) { Return }; If (EB02 != 0x14000004) { Return }
    If (!LEOW ()) { Return }; If (EB03) { Return }
    If (!LEOW ()) { Return }; If (ECLS != 0x02800005) { Return }
    If (!LEOW ()) { Return }; If (ESUB != 0x437514E4) { Return }
    If (!LEOW ()) { Return }; K127 = ECMD
    K126 = RCMD
    If ((K127 != 2) || (K126 != 2) || (RWIN != 0x14401400)) { Return }
    If (!K104 ()) { Return }; If (!LPRE ()) { Return }
    LPHZ = 5
    LBAR = 8
    LRDS = One
    LCHP = CCHP
    If (LCHP != 0x10054375) { Return }; If (!LEOW ()) { Return }
    If (DSTA == One) { If (!AKBL ()) { LEXT = One; Return } }
    If (!FOWN && !TGOW && (QSTA == 3)) { USNP () }
    LOBS = One
    LBAR = Zero

}
Method (LREN, 0, NotSerialized) { If (!LLOC ()) { Return (Zero) }
        If (K117) {
            Local0 = RCMD
            If ((Local0 != LRCM) && (Local0 != (LRCM | 2))) { Return (Zero) }
            If (Local0 != LRCM) { RCMD = LRCM }
            If (RCMD != LRCM) { Return (Zero) }
            K117 = Zero
        }
        Return (One)
    }
Method (LEPN, 0, NotSerialized) {
    If (K118) {
        If (!LCOK ()) { Return (Zero) }; If (EVID != 0x447514E4) { Return (Zero) }
        If (!LCOK ()) { Return (Zero) }
        Local0 = ECMD
        If ((Local0 != Zero) && (Local0 != 2)) { Return (Zero) }
        If (Local0 == 2) {
            If (!LCOK ()) { Return (Zero) }
            ECMD = Zero
        }
        K118 = Zero
        If (!LEOW ()) { Return (Zero) }
    }
    If (UBOW) {
        If (!LEOW ()) { Return (Zero) }
        If (EB01 || EB03 || (EB00 != 0x14400004)) { Return (Zero) }
        Local0 = EB02
        If ((Local0 != 4) && (Local0 != 0x14000004)) { Return (Zero) }
        If (Local0 != 4) {
            If (!LEOW ()) { Return (Zero) }
            EB02 = 4
        }
        If (!LEOW ()) { Return (Zero) }; If (EB02 != 4) { Return (Zero) }
        UBOW = Zero
    }
    If (K120) {
        // Only BAR0-low was written. Refuse a third value on the BAR,
        // an externally assigned BAR2, or either high half changing.
        If (!LEOW ()) { Return (Zero) }; If (EB01 != K11A) { Return (Zero) }
        If (!LEOW ()) { Return (Zero) }; If (EB02 != K11B) { Return (Zero) }
        If (!LEOW ()) { Return (Zero) }; If (EB03 != K11C) { Return (Zero) }
        If (!LEOW ()) { Return (Zero) }; Local0 = EB00
        If ((Local0 != K119) && (Local0 != 0x14400004)) { Return (Zero) }
        If (Local0 != K119) {
            If (!LEOW ()) { Return (Zero) }
            EB00 = K119
        }
        If (!LEOW ()) { Return (Zero) }; If (EB00 != K119) { Return (Zero) }
        K120 = Zero
    }
    Return (One)
}
Method (K10E, 0, NotSerialized) { If (!LLOC ()) { Return (Zero) }; If (K11F) {
            Local0 = RWIN
            If ((Local0 != 0x14401400) && (Local0 != K121)) { Return (Zero) }
            RWIN = K121
            If (RWIN != K121) { Return (Zero) }
            K11F = Zero
        }
        Return (One)
    }
Method (LCLR, 0, NotSerialized) {
        If (LPHZ < 2) { Return (One) }; If (!LLOC ()) { Return (Zero) }
        If (USOW) {
            If (!USEL (USAV)) { Return (Zero) }
            If (!UOWN ()) { Return (Zero) }; If (CWND != USAV) { Return (Zero) }
            USOW = Zero
        }
        If (!LREN ()) { Return (Zero) }
        If (!LEPN ()) { Return (Zero) }
        If (LOBS) {
            If (!LEOW ()) { Return (Zero) }; LECO = ECMD
            If (!LEOW ()) { Return (Zero) }; If (EB00 != 4) { Return (Zero) }
            If (!LEOW ()) { Return (Zero) }; If (EB01) { Return (Zero) }
            If (!LEOW ()) { Return (Zero) }; If (EB02 != 4) { Return (Zero) }
            If (!LEOW ()) { Return (Zero) }; If (EB03) { Return (Zero) }
        }
        If (!K10E ()) { Return (Zero) }; If (!K105 ()) { Return (Zero) }
        If (!LCCF ()) { Return (Zero) }; Return (LVIE (LSAV))
    }
// SPDX-License-Identifier: GPL-2.0-only
// N976N channel 0. Ordered DENT/DEXT/DQUX run under DCTL's serialized token.
Name (LVER, One)
Name (LSTA, Zero)
Name (LERR, Zero)
Name (LIDX, Zero)
Name (LVID, Zero)
Name (LPER, Zero)
Name (LRAI, Zero)
Name (LLTS, Zero)
Name (LSTS, Zero)
Name (LRCO, 0xFFFFFFFF)
Name (LECO, 0xFFFFFFFF)
Name (LIRQ, 0xFFFFFFFF)
Name (LWIN, Zero)
Name (TOWN, Zero)
Name (TSCQ, Zero)
Name (RFLG, Zero)
Name (RTOK, Zero)
Name (RWHO, Zero)
Name (RPER, 0xFFFFFFFF)
Name (RRAI, 0xFFFFFFFF)
Name (RLTS, 0xFFFFFFFF)
Name (RIEN, 0xFFFFFFFF)
Name (RBAK, Zero)
Name (RVID, Zero)
Name (RCHP, Zero)

// host-v0.h: interrupt enables. The W1C pending words at 0x00/04/08
// are never mistaken for masks, acknowledged or cleared by this transaction.
Method (LMSK, 0, NotSerialized) { Return ((IQF3 ^ TGIE) | IQF4 | IQF5 | M010 | DBUS | M011) }
// Return false before touching any new register if a shared gate or pad owner changed.
Method (TPAD, 0, NotSerialized) {
    If (!DCLK ()) { Return (Zero) }
    Local0 = Zero
    While (Local0 < 6) {
        Local1 = DRED (Local0)
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & DerefOf (DMSK[Local0])) != DerefOf (DVAL[Local0]))) { Return (Zero) }
        Local0++
    }
    If (LMSK ()) { Return (Zero) }
    Return (One)
}
// Store only this field. Before the first write, snapshot the original and
// reject unexpected prior owners on shared fields. Dword register writes never
// merge in a W1C status: DBI LinkControl and LinkControl2 use WordAcc.
// Port field 24 owns PCS+0xEC[3] across D0. The training layer temporarily
// releases that field through slot 26; its snapshot must remain 8 for D0Exit.
Name (HVER, One)
Name (HTOK, Zero)
Name (HSTA, Zero)
Name (HERR, Zero)
Name (HIDX, 0xFFFFFFFF)
Name (HWRC, Zero)
Name (HBEF, 0xFFFFFFFF)
Name (HPRE, 0xFFFFFFFF)
Name (HAFT, 0xFFFFFFFF)
Name (HEND, 0xFFFFFFFF)
Name (HOBS, 0xFFFFFFFF)
Method (HINI, 0, NotSerialized) {
    HTOK = DTOK; HSTA = Zero; HERR = Zero; HWRC = Zero
    HIDX = 0xFFFFFFFF; HOBS = 0xFFFFFFFF
    HBEF = 0xFFFFFFFF; HPRE = 0xFFFFFFFF; HAFT = 0xFFFFFFFF; HEND = 0xFFFFFFFF
}
Method (HBAD, 3, NotSerialized) {
    If (!HERR) { HERR = Arg0; HIDX = Arg1; HOBS = Arg2 }
    DCON = One
    Return (Zero)
}
// DCTL's serialized token holds all port fields. TSEQ legitimately changed
// the private PHY and brought PERST# high, so DHLD/DCOL no longer describe
// this phase. Check the live gates before accessing ELBI or PCS.
Method (HENV, 1, NotSerialized) {
    If (HERR || DCON || (DSTA != One) || (LSTA != One) || !HTOK ||
        (HTOK != DTOK) || (HTOK != DHWM) || (DDEP != 26) ||
        (DOLD != 0x03FFFFFF) || (DNEW != 0x03FFFFFF) ||
        (LCFG || LMEM || DRCO || DECO) || (TOWN & 0xFC000000)) {
        Return (HBAD (One, Arg0, 0xFFFFFFFF))
    }
    Local0 = DerefOf (DSAV[24])
    If ((Local0 != JGET (168)) || (Local0 & ~8) ||
        ((Local0 == 8) != ((DCHG & 0x01000000) == Zero))) {
        Return (HBAD (One, Arg0, Local0))
    }
    If (!TPAD ()) { Return (HBAD (2, Arg0, 0xFFFFFFFF)) }
    Local0 = X001
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != 0x20)) { Return (HBAD (3, Arg0, Local0)) }
    Local0 = X000
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 4) != 4)) { Return (HBAD (3, Arg0, Local0)) }
    Local0 = DL12
    If (Local0 != Zero) { Return (HBAD (3, Arg0, Local0)) }
    Local0 = X019
    If (Local0 != One) { Return (HBAD (3, Arg0, Local0)) }
    Local0 = X018
    If (Local0 != Zero) { Return (HBAD (3, Arg0, Local0)) }
    Local0 = X01E
    If ((Local0 == 0xFFFFFFFF) || (Local0 & 31)) { Return (HBAD (3, Arg0, Local0)) }
    Return (One)
}
Method (HBEG, 0, NotSerialized) {
    If ((HSTA != Zero) || (TOWN != 7)) { Return (HBAD (One, 0xFFFFFFFF, TOWN)) }
    If (!HENV (0xFFFFFFFF)) { Return (Zero) }
    HBEF = X015
    If ((HBEF == 0xFFFFFFFF) || !(HBEF & 8)) { Return (HBAD (4, 0xFFFFFFFF, HBEF)) }
    HSTA = One
    Return (One)
}
Method (HARM, 0, NotSerialized) {
    If ((HSTA != One) || (TOWN != 0x03FFFF)) { Return (HBAD (One, 0xFFFFFFFF, TOWN)) }
    If (!HENV (0xFFFFFFFF)) { Return (Zero) }
    // Verify the completed private PHY/PCS/ELBI recipe against its own
    // last-written fields. These 18 entries contain no DBI register.
    Local0 = Zero
    While (Local0 < 18) {
        Local1 = TRED (Local0)
        If ((Local1 == 0xFFFFFFFF) ||
            ((Local1 & DerefOf (TMSK[Local0])) != DerefOf (TLST[Local0]))) {
            Return (HBAD (3, Local0, Local1))
        }
        Local0++
    }
    HPRE = X015; HSTA = 2
    If ((HPRE == 0xFFFFFFFF) || ((HPRE | 8) != HBEF)) {
        Return (HBAD (5, 0xFFFFFFFF, HPRE))
    }
    Local0 = X015
    If (Local0 != HPRE) { Return (HBAD (5, 0xFFFFFFFF, Local0)) }
    // Only the known-held single bit may have been reset. Never change DSAV
    // or create a training-slot snapshot of the reset-cleared value.
    If (!(HPRE & 8)) { HWRC = One; X015 = (HPRE | 8) }
    HAFT = X015
    If (HAFT != HBEF) { Return (HBAD (6, 0xFFFFFFFF, HAFT)) }
    HSTA = 3
    Return (One)
}
// Check immediately before each local DBI access, including masked write
// readback and each delayed speed-change poll. A second loss is never repaired.
Method (HGAT, 1, NotSerialized) {
    If ((HSTA != 3) || ((TOWN & 0x03FFFF) != 0x03FFFF)) {
        Return (HBAD (One, Arg0, TOWN))
    }
    If (!HENV (Arg0)) { Return (Zero) }
    Local0 = X015
    If (Arg0 == 0xFFFFFFFF) {
        HEND = Local0
        If (Local0 != HAFT) { Return (HBAD (8, Arg0, Local0)) }
        HSTA = 4
    } Else {
        If (Local0 != HAFT) { Return (HBAD (7, Arg0, Local0)) }
    }
    Return (One)
}
Method (HRED, 1, NotSerialized) {
    If ((Arg0 >= 18) && (Arg0 <= 30) && (Arg0 != 26) && (Arg0 != 27)) {
        If (!HGAT (Arg0)) { Return (0xFFFFFFFF) }
    }
    If (Arg0 == 28) { Return (M00E) }
    If (Arg0 == 29) { Return (M00F) }
    If (Arg0 == 30) { Return (RCMD) }
    Return (TRED (Arg0))
}
Method (HWRT, 2, NotSerialized) {
    If ((Arg0 >= 18) && (Arg0 <= 25)) {
        If (!HGAT (Arg0)) { Return (Zero) }
    }
    Return (TWRT (Arg0, Arg1))
}
// The validity words distinguish a real all-ones read from an unreached operand.
Name (JLRP, Buffer (96) {0x4C,0x4E,0x4B,0x31,96})
CreateDWordField (JLRP, 8, JLTK)
CreateDWordField (JLRP, 12, JLST) // never reached, active, stopped, passed 0x34
CreateDWordField (JLRP, 16, JLPH) // enable=1, poll=2, delayed read=3, windows=4, done=5
CreateDWordField (JLRP, 20, JLWH)
CreateDWordField (JLRP, 24, JLCT) // number of first-window calls, includes successful one
CreateDWordField (JLRP, 28, JLOK) // first window passed
CreateDWordField (JLRP, 32, JLEV) // enable pre/post read mask
CreateDWordField (JLRP, 36, JLBE)
CreateDWordField (JLRP, 40, JLAF)
CreateDWordField (JLRP, 44, JLVM) // present groups in last stability sample
CreateDWordField (JLRP, 48, JLEN)
CreateDWordField (JLRP, 52, JLCO)
CreateDWordField (JLRP, 56, JLPG)
CreateDWordField (JLRP, 60, JLRG)
CreateDWordField (JLRP, 64, JLPR)
CreateDWordField (JLRP, 68, JLRA)
CreateDWordField (JLRP, 72, JLLT)
CreateDWordField (JLRP, 76, JLLS)
CreateDWordField (JLRP, 80, JLLC)
CreateDWordField (JLRP, 84, JLCM)
CreateDWordField (JLRP, 88, JLFS) // X01E and X01F in the first passing sample
CreateDWordField (JLRP, 92, JLFL)

// Called only from 0x34 inside serialized DCTL. Preserve eager AML reads,
// including separate GPIO reads for the invalid-data and asserted-bit tests.
Method (JLSM, 0, NotSerialized) {
    JLVM = Zero; JLWH = 2
    If (!TPAD ()) { Return (Zero) }
    Local0 = X018; Local1 = X019; Local2 = X000; Local3 = X001
    JLEN = Local0; JLCO = Local1; JLPG = Local2; JLRG = Local3; JLVM = One
    If ((Local0 != One) || (Local1 != One)) { JLWH = 3; Return (Zero) }
    If ((Local2 == 0xFFFFFFFF) || (Local3 == 0xFFFFFFFF)) { JLWH = 4; Return (Zero) }

    Local2 = X000; Local3 = X001
    JLPR = Local2; JLRA = Local3; JLVM = 3
    If (((Local2 & 4) != 4) || ((Local3 & 0x20) != 0x20)) { JLWH = 5; Return (Zero) }
    Local0 = X01E; JLLT = Local0; JLVM = 7
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 31) != 0x11)) { JLWH = 6; Return (Zero) }
    LSTS = X01F; Local1 = X021; Local2 = RCMD
    JLLS = LSTS; JLLC = Local1; JLCM = Local2; JLVM = 15
    If ((LSTS == 0xFFFFFFFF) || (Local1 == 0xFFFFFFFF)) { JLWH = 7; Return (Zero) }
    If (((LSTS >> 16) & 0xBFF) != 0x11) { JLWH = 8; Return (Zero) }
    If ((Local1 & 0x100000) && !(LSTS & 0x20000000)) { JLWH = 9; Return (Zero) }
    If (Local2) { JLWH = 10; Return (Zero) }
    JLWH = Zero; Return (One)
}

Method (JLUP, 0, NotSerialized) {
    JLTK = DTOK; JLST = One; JLPH = One; JLWH = One
    JLCT = Zero; JLOK = Zero; JLEV = Zero; JLVM = Zero
    If (!TSET (27, One, Zero)) { JLST = 2; Return (Zero) }
    JLPH = 2
    While (JLCT < 40) {
        JLCT++
        If (JLSM ()) { JLOK = One; JLFS = JLLT; JLFL = JLLS; Break }
        Sleep (5)
    }
    If (!JLOK) { JLST = 2; Return (Zero) }
    Sleep (100)
    JLPH = 3
    If (!JLSM ()) { JLST = 2; Return (Zero) }
    JLPH = 4
    If (!LWND (3)) { DCON = One; JLWH = 11; JLST = 2; Return (Zero) }
    JLPH = 5; JLST = 3; Return (One)
}

Method (TSET, 3, NotSerialized) {
    LIDX = Arg0
    Local0 = HRED (Arg0); If (Arg0 == 27) { JLBE = Local0; JLEV = One }; Local1 = DerefOf (TMSK[Arg0]); Local2 = (Local0 & Local1)
    If (Local0 == 0xFFFFFFFF) { DCON = One; Return (Zero) }
    If (TOWN & (One << Arg0)) {
        If (Local2 != DerefOf (TLST[Arg0])) { DCON = One; Return (Zero) }
    } Else {
        If ((Arg2 != 0xFFFFFFFF) && (Local2 != Arg2)) { DCON = One; Return (Zero) }
        TSAV[Arg0] = Local2; TLST[Arg0] = Local2
        TOWN |= (One << Arg0)
    }
    If (Local2 == Arg1) { Return (One) }
    If ((Arg0 == 19) && (Local0 & 0x20000)) { Return (Zero) }
    If (!HWRT (Arg0, ((Local0 & ~Local1) | Arg1))) { Return (Zero) }
    Local3 = HRED (Arg0)
    If (Arg0 == 27) { JLAF = Local3; JLEV = 3 }
    If (Local3 == 0xFFFFFFFF) { DCON = One; Return (Zero) }
    Local4 = (Local3 & Local1)
    If (Arg0 == 4) {
        // In KOR12 the MUX store is 0x0c; PHOTO2/TWRP read bit 3 low.
        // Do not relax lane ownership or the later restore readback.
        If ((Local0 ^ Local3) & 0x1000) { DCON = One; Return (Zero) }
        If (!((Local4 ^ Arg1) & 0xF6)) { TLST[Arg0] = Local4; Return (One) }
    }
    If ((Arg0 == 25) && (Arg1 == 0x20000) && !Local2) {
        // The controller consumes DIRECT_SPEED_CHANGE; zero can be its
        // immediate completion. Actual speed/width/L0 are checked later.
        TSCQ = One
        TLST[25] = Local4
        Return (One)
    }
    If (Local4 != Arg1) { If (Local4 != Local2) { DCON = One }; Return (Zero) }
    TLST[Arg0] = Local4; Return (One)
}
Method (TREV, 1, NotSerialized) {
    If (!(TOWN & (One << Arg0))) { Return (One) }
    LIDX = Arg0
    Local0 = TRED (Arg0); Local1 = DerefOf (TMSK[Arg0]); Local2 = DerefOf (TLST[Arg0]); Local3 = DerefOf (TSAV[Arg0])
    If ((Arg0 == 25) && TSCQ && !Local3 && (Local0 != 0xFFFFFFFF) && !(Local0 & Local1)) { Local2 = Zero }
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & Local1) != Local2)) { Return (Zero) }
    If (Local2 != Local3) { TWRT (Arg0, ((Local0 & ~Local1) | Local3)); Local0 = TRED (Arg0) }
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & Local1) != Local3)) { Return (Zero) }
    TOWN &= ~(One << Arg0); Return (One)
}
Method (TPUL, 2, NotSerialized) {
    Local0 = TRED (Arg0)
    If (Local0 > One) { DCON = One; Return (Zero) }
    If (!TSET (Arg0, One, 0xFFFFFFFF)) { Return (Zero) }; Stall (10)
    If (!TSET (Arg0, Zero, One)) { Return (Zero) }; Stall (10)
    If (!TSET (Arg0, One, Zero)) { Return (Zero) }
    If (Arg1 == 100) { Stall (50); Stall (50) } Else { Stall (10) }
    Return (One)
}
Method (TSEQ, 0, NotSerialized) {
    If (!TSET (6, 0x11, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (7, 2, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (8, Zero, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (3, 2, JGET (176))) { Return (Zero) }
    Local0 = X017
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1000) != JGET (192))) { DCON = One; Return (Zero) }
    If (!TSET (4, 0x0C, JGET (184))) { Return (Zero) }
    If ((X017 & 0xFE) != DerefOf (TLST[4])) { DCON = One; Return (Zero) }
    If (!TSET (5, 0x1000, JGET (192))) { Return (Zero) }
    Local0 = X017
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x10FE) != (DerefOf (TLST[4]) | 0x1000))) { DCON = One; Return (Zero) }
    If (!TPUL (9, 10)) { Return (Zero) }
    // Private PHY 26-MHz common/lane recipe from Samsung 9820_cal.c.
    // Reset/powerdown return the analog domain to its canonical standby.
    TCAL ()
    If ((X01B != 0xC0) || (X01A != 0x7E)) { DCON = One; Return (Zero) }
    If (!TSET (12, 0x70, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (13, 0x87, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (14, 0x50, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (15, 0x10, 0xFFFFFFFF)) { Return (Zero) }
    If (!TPUL (10, 10)) { Return (Zero) }
    If (!TPUL (11, 100)) { Return (Zero) }
    If (!TSET (16, 0xC0, 0xFFFFFFFF)) { Return (Zero) }; Stall (20)
    If (!TSET (16, 0x80, 0xC0)) { Return (Zero) }
    If (!TSET (16, Zero, 0x80)) { Return (Zero) }
    Return (TSET (17, Zero, 0xFFFFFFFF))
}
Method (TRCP, 0, NotSerialized) {
    Local0 = HRED (28); Local1 = HRED (29)
    If (((Local0 & 0x7F0000) != 0x10000) || ((Local1 & 0xF000FF) != 0x400010) ||
        (((Local1 >> 16) & 15) < 2) || HRED (30)) { DCON = One; Return (Zero) }
    If (!TSET (18, 0x10000, 0xFFFFFFFF)) { Return (Zero) }
    // Cold reset can retain a previous SEC directed-speed request. Never
    // replay that pulse in an RMW to a different width field in the same word.
    Local2 = Zero
    While (Local2 < 10) {
        Local3 = HRED (25)
        If (Local3 == 0xFFFFFFFF) { DCON = One; Return (Zero) }
        If (!(Local3 & 0x20000) || ((Local3 & 0x1F00) == 0x100)) { Break }
        Sleep (One); Local2++
    }
    If (Local2 == 10) { Return (Zero) }
    If (!TSET (19, 0x100, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (20, 0x10100, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (21, 0x1A, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (22, Zero, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (23, One, 0xFFFFFFFF)) { Return (Zero) }
    If (!TSET (24, Zero, 0xFFFFFFFF)) { Return (Zero) }
    Local2 = HRED (25)
    If (Local2 == 0xFFFFFFFF) { DCON = One; Return (Zero) }
    If (Local2 & 0x20000) { TSCQ = 2 }
    Else { If (!TSET (25, 0x20000, Zero)) { Return (Zero) } }
    Return (One)
}
// Check every inbound/outbound route after reset and again while D0 still owns
// L0. The two active temporary routes have already been restored at this point.
Method (LGAT, 0, NotSerialized) {
    If (X019 != One) { Return (Zero) }
    Local0 = X015
    If (Local0 == 0xFFFFFFFF) { Return (Zero) }
    If (Local0 & 8) { Return (One) }
    Local0 = X01E
    Return ((X018 == One) && (Local0 != 0xFFFFFFFF) && ((Local0 & 31) == 0x11))
}
// First LWND rejection for this boot. QVAL is published after all fields;
// DCTL serializes all callers. No method evaluates hardware to format a record.
Name (QVER, One)
Name (QVAL, Zero)
Name (QTOK, Zero)
Name (QSIT, Zero)
Name (QERR, Zero)
Name (QIDX, 0xFFFFFFFF)
Name (QRAW, Zero)
Name (QEXP, Zero)
Name (QMSK, Zero)
Name (QAUX, 0xFFFFFFFF)
Name (QSTG, Zero)
Name (QDPS, Zero)

Method (QBAD, 7, NotSerialized) {
    If (!QVAL) {
        QTOK = DTOK; QSIT = Arg0; QERR = Arg1; QIDX = Arg2
        QRAW = Arg3; QEXP = Arg4; QMSK = Arg5; QAUX = Arg6
        QSTG = LERR; QDPS = DSTA
        QVAL = One
    }
    Return (Zero)
}
// Same clock and pad loops as DCLK/TPAD, now retaining their already-read
// raw operand, required value, comparison mask and descriptor index.
Method (QFLD, 4, NotSerialized) {
    Local0 = Arg2
    While (Local0 < Arg3) {
        Local1 = DRED (Local0)
        Local2 = DerefOf (DMSK[Local0]); Local3 = DerefOf (DVAL[Local0])
        If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != Local3)) {
            Return (QBAD (Arg0, Arg1, Local0, Local1, Local3, Local2, 0xFFFFFFFF))
        }
        Local0++
    }
    Return (One)
}
Method (QPAD, 1, NotSerialized) {
    If (!QFLD (Arg0, One, 6, 19)) { Return (Zero) }
    If (!QFLD (Arg0, 2, Zero, 6)) { Return (Zero) }
    // All six enable words are read even if the first one is already set.
    Local0 = IQF3; Local1 = IQF4; Local2 = IQF5; Local3 = M010; Local4 = DBUS; Local5 = M011
    Local6 = (Local0 | Local1 | Local2 | Local3 | Local4 | Local5)
    If (!Local6) { Return (One) }
    If (Local0) { Return (QBAD (Arg0, 3, 0, Local0, Zero, 0xFFFFFFFF, Local6)) }
    If (Local1) { Return (QBAD (Arg0, 3, 1, Local1, Zero, 0xFFFFFFFF, Local6)) }
    If (Local2) { Return (QBAD (Arg0, 3, 2, Local2, Zero, 0xFFFFFFFF, Local6)) }
    If (Local3) { Return (QBAD (Arg0, 3, 3, Local3, Zero, 0xFFFFFFFF, Local6)) }
    If (Local4) { Return (QBAD (Arg0, 3, 4, Local4, Zero, 0xFFFFFFFF, Local6)) }
    Return (QBAD (Arg0, 3, 5, Local5, Zero, 0xFFFFFFFF, Local6))
}
Method (QGAT, 2, NotSerialized) {
    Local0 = X019
    If (Local0 != One) { Return (QBAD (Arg0, 4, Arg1, Local0, One, 0xFFFFFFFF, 0xFFFFFFFF)) }
    Local0 = X015
    If (Local0 == 0xFFFFFFFF) { Return (QBAD (Arg0, 5, Arg1, Local0, 8, 8, 0xFFFFFFFF)) }
    If (Local0 & 8) { Return (One) }
    Local0 = X01E; Local1 = X018
    If (Local1 != One) { Return (QBAD (Arg0, 6, Arg1, Local1, One, 0xFFFFFFFF, Local0)) }
    If ((Local0 == 0xFFFFFFFF) || ((Local0 & 31) != 0x11)) {
        Return (QBAD (Arg0, 7, Arg1, Local0, 0x11, 31, Local1))
    }
    Return (One)
}
Method (LWND, 1, NotSerialized) {
    If (!QPAD (Arg0)) { Return (Zero) }
    If (!QGAT (Arg0, 0xFFFFFFFF)) { Return (Zero) }
    Local3 = BSEL; Local4 = RCMD
    If (Local3 != DVPT) { Return (QBAD (Arg0, 8, 0xFFFFFFFF, Local3, DVPT, 0xFFFFFFFF, Local4)) }
    If (Local4) { Return (QBAD (Arg0, 9, 0xFFFFFFFF, Local4, Zero, 0xFFFFFFFF, Local3)) }
    If ((DWIN < 4) || (DWIN > 16) || (DWIN & One)) {
        Return (QBAD (Arg0, 0x0A, 0xFFFFFFFF, DWIN, 4, 0xFFFFFFFF, 16))
    }
    BSEL = 0xFF; Local0 = BSEL
    If (((Local0 + One) * 2) != DWIN) {
        Return (QBAD (Arg0, 0x0B, 0xFFFFFFFF, Local0, ((DWIN >> 1) - One), 0xFFFFFFFF, DWIN))
    }
    Local1 = Zero; Local2 = Local0
    While (Local1 < DWIN) {
        If (!QGAT (Arg0, Local1)) { Return (Zero) }
        Local3 = BSEL
        If (Local3 != Local2) { Return (QBAD (Arg0, 0x0C, Local1, Local3, Local2, 0xFFFFFFFF, 0xFFFFFFFF)) }
        Local2 = Local1
        If (Local1 > Local0) { Local2 = ((One << 31) | (Local1 - Local0 - One)) }
        BSEL = Local2; Local3 = BSEL
        If (Local3 != Local2) { Return (QBAD (Arg0, 0x0D, Local1, Local3, Local2, 0xFFFFFFFF, 0xFFFFFFFF)) }
        Local3 = TCTL
        If (Local3 & 0x80000000) {
            If (BSEL == Local2) { BSEL = DVPT }
            Return (QBAD (Arg0, 0x0E, Local1, Local3, Zero, 0x80000000, Local2))
        }
        Local1++
    }
    Local3 = BSEL
    If (Local3 != Local2) { Return (QBAD (Arg0, 0x0F, Local1, Local3, Local2, 0xFFFFFFFF, 0xFFFFFFFF)) }
    BSEL = DVPT; LWIN = Local1
    Local3 = BSEL
    If (Local3 != DVPT) { Return (QBAD (Arg0, 0x10, 0xFFFFFFFF, Local3, DVPT, 0xFFFFFFFF, 0xFFFFFFFF)) }
    Return (One)
}
Method (LSTO, 0, NotSerialized) {
    If (!TPAD ()) { Return (Zero) }
    If ((X018 != One) || (X019 != One) || (X000 == 0xFFFFFFFF) || (X001 == 0xFFFFFFFF)) { Return (Zero) }
    If (((X000 & 4) != 4) || ((X001 & 0x20) != 0x20)) { Return (Zero) }
    Local0 = X01E; If ((Local0 == 0xFFFFFFFF) || ((Local0 & 31) != 0x11)) { Return (Zero) }
    LSTS = X01F; Local1 = X021
    Return ((LSTS != 0xFFFFFFFF) && (Local1 != 0xFFFFFFFF) &&
            (((LSTS >> 16) & 0xBFF) == 0x11) && (!(Local1 & 0x100000) || (LSTS & 0x20000000)) && (RCMD == Zero))
}
Method (LUPP, 0, NotSerialized) {
    HINI ()
    LSTA = One; TSCQ = Zero; LERR = 0x30; LPHZ = Zero; LEXT = Zero; LOBS = Zero
    LRDS = Zero; LVID = Zero; LCHP = Zero; LWIN = Zero; LRCO = 0xFFFFFFFF; LECO = 0xFFFFFFFF
    LPER = 0xFFFFFFFF; LRAI = 0xFFFFFFFF; LLTS = 0xFFFFFFFF; LSTS = 0xFFFFFFFF; LIRQ = 0xFFFFFFFF
    If (DRCO || TOWN || LCFG || LMEM || (BCHP != 0x10054375) || (BOBS != One) || (BRDS != One)) { DCON = One; Return (Zero) }
    If (!DHLD ()) { DCON = One; Return (Zero) }
    If (!TSET (0, 0x20, Zero)) { Return (Zero) }; Sleep (100)
    If (!TPAD ()) { DCON = One; Return (Zero) }
    If ((X019 != One) || (X018 != Zero) || (X000 & 4) || ((X001 & 0x20) != 0x20)) { DCON = One; Return (Zero) }
    LERR = 0x31
    If (!TSET (2, Zero, One)) { Return (Zero) }; Stall (20)
    If (!TSET (2, One, Zero)) { Return (Zero) }
    // A private core reset intervened. Recheck all inbound/outbound windows
    // before modifying root bus routing or releasing endpoint reset.
    If (!LWND (1)) { DCON = One; Return (Zero) }
    If (!TSET (1, 4, Zero)) { Return (Zero) }; Sleep (20)
    If (!TPAD ()) { DCON = One; Return (Zero) }
    LERR = 0x32; If (!HBEG ()) { Return (Zero) }
    If (!TSEQ ()) { Return (Zero) }
    LERR = 0x33; If (!HARM ()) { Return (Zero) }
    If (!TRCP ()) { Return (Zero) }
    If (!HGAT (0xFFFFFFFF)) { Return (Zero) }
    If (!LWND (2)) { DCON = One; Return (Zero) }
    HSTA = 5
    If (!TSET (26, Zero, 8)) { Return (Zero) }
    LERR = 0x34
    If (!JLUP ()) { Return (Zero) }
    LERR = 0x35
    LPRB ()
    If (LEXT) { DCON = One; Return (Zero) }
    If (!LCLR ()) { DCON = One; Return (Zero) }
    If (!LOBS || (LRDS != One) || (LCHP != 0x10054375) || (LVID != 0x447514E4) || LBAR || LECO) { Return (Zero) }
    LERR = 0x36
    If (!LSTO ()) { DCON = One; Return (Zero) }
    If (!LWND (4)) { DCON = One; Return (Zero) }
    If (UBOW || USOW) { DCON = One; Return (Zero) }; UCLS = One
    LRCO = RCMD; LPER = (X000 & 4); LRAI = (X001 & 0x20); LLTS = (X01E & 31); LIRQ = LMSK ()
    If (LRCO || LIRQ || (LPER != 4) || (LRAI != 0x20) || (LLTS != 0x11)) { DCON = One; Return (Zero) }
    LSTA = 2; LERR = Zero; Return (One)
}
// Roots with a lost clock/owner must never be reset in an attempt to recover.
Name (YVER, 2)
Name (YTOK, Zero)
Name (YWHO, Zero)
Name (YSTA, Zero)
Name (YLNK, 0xFFFFFFFF)
Name (YWAI, Zero)
Name (YENA, 0xFFFFFFFF)
// LRET is also used by failed D0 entry. Retain the last accepted release.
Method (YREC, 4, NotSerialized) {
    If (DSTA == 3) {
        YLNK = Arg1; YWAI = Arg2; YENA = Arg3; YSTA = Arg0
    }
}
Method (LRET, 0, NotSerialized) {
    If (!TPAD ()) { Return (Zero) }
    If (LCFG || LMEM || LEXT) { Return (Zero) }
    // Preflight every acquired control before isolation. Never touch gated DBI
    // while the core reset is asserted or electrical idle blocks a down-link read.
    If (X019 != One) {
        // The only recoverable asserted core reset here is our failed
        // deassertion before PERST release/any training or endpoint access.
        If (!(TOWN & 4) || DerefOf (TLST[2]) || (X000 & 4) || X018 || (X01E & 31)) { Return (Zero) }
        If (!TREV (2)) { Return (Zero) }
        If (X019 != One) { Return (Zero) }
    }
    // If the local link still permits DBI access, detect foreign BME/routes
    // before any change at all, including the PCS electrical-idle override.
    If (LGAT ()) { If (!LWND (5)) { Return (Zero) } }
    // PCIe Link Control and the speed-change request can self-clear. Assert the
    // safe local electrical-idle override before shutdown and down-link DBI.
    If ((DSTA == 3) && (YWHO == 3)) {
        If ((TOWN != 0x0FFFFFFF) || (DerefOf (TSAV[26]) != 8) || DerefOf (TLST[26])) { Return (ZBAD (One)) }
    }
    If (TOWN & (One << 26)) { If (!TREV (26)) { Return (Zero) } }
    // The down-link DBI path must now be available even on training timeout.
    // Recheck root command and every viewport before disabling LTSSM or power.
    If (!LWND (6)) { Return (Zero) }
    If (TSCQ == One) {
        // Only this one hardware-consumed trigger may return to its captured
        // zero. All persistent RC/PHY settings keep exact-last-value checks.
        Local0 = TRED (25)
        If (Local0 == 0xFFFFFFFF) { Return (Zero) }
        If (!(Local0 & 0x20000)) { TLST[25] = Zero }
    }
    Local0 = Zero
    While (Local0 < 28) {
        If (TOWN & (One << Local0)) {
            Local1 = TRED (Local0); Local2 = DerefOf (TMSK[Local0])
            If ((Local0 == 25) && TSCQ && (Local1 != 0xFFFFFFFF) && !(Local1 & Local2)) { TLST[25] = Zero }
            If ((Local1 == 0xFFFFFFFF) || ((Local1 & Local2) != DerefOf (TLST[Local0]))) { Return (Zero) }
        }
        Local0++
    }
    If ((DSTA == 3) && (YWHO == 3)) {
        If (!ZPME ()) { Return (Zero) }
    } Else {
        If (!TREV (27)) { Return (Zero) }
        Local0 = Zero
        While (Local0 < 40) {
            Local1 = X01E
            If (Local1 == 0xFFFFFFFF) { YREC (2, Local1, Local0, 0xFFFFFFFF); Return (Zero) }
            If (!(Local1 & 31)) { Break }
            Sleep (One); Local0++
        }
        Local2 = X018
        If (Local0 == 40) { YREC (3, Local1, Local0, Local2); Return (Zero) }
        If (Local2) { YREC (4, Local1, Local0, Local2); Return (Zero) }
        YREC (5, Local1, Local0, Local2)
        If (!TREV (1)) { Return (Zero) }
    }
    If (!TREV (5)) { Return (Zero) }
    If (!TREV (4)) { Return (Zero) }
    If (!TREV (3)) { Return (Zero) }
    If (!TREV (0)) { Return (Zero) }
    // DBI was awakened with D0IRQ1's clock and electrical-idle override.
    Local0 = 26
    While (Local0 > 6) {
        Local0--
        If (!TREV (Local0)) { Return (Zero) }
    }
    If (!TREV (2)) { Return (Zero) }
    If (TOWN || !DCOL ()) { Return (Zero) }
    Return (One)
}
Method (LEXI, 0, NotSerialized) {
    LERR = 0x40
    If ((LSTA != 2) || !LSTO ()) { Return (Zero) }
    If (!LWND (7)) { Return (Zero) }
    // Revalidate current endpoint ownership before asserting PERST. Reopen
    // CFG0 only; BAR decoding and bus mastering stay off during the release.
    LSAV = DVPT; LVPT = DVPT
    If (!LOCF ()) { Return (Zero) }
    If (!LEOW ()) { Return (Zero) }
    If (EB00 != 4) { Return (Zero) }
    If (!LEOW ()) { Return (Zero) }; If (EB01) { Return (Zero) }
    If (!LEOW ()) { Return (Zero) }; If (EB02 != 4) { Return (Zero) }
    If (!LEOW ()) { Return (Zero) }; If (EB03) { Return (Zero) }
    If (!LCCF ()) { Return (Zero) }; If (!LVIE (LSAV)) { Return (Zero) }
    If (!LWND (8)) { Return (Zero) }
    LERR = 0x41
    If (!LRET ()) { Return (Zero) }
    // These values are sampled while gates are still on. The upper port
    // transaction verifies its own complete 26-field restore before RTOK.
    Local0 = X01E; RLTS = Local0 & 31; RPER = X000 & 4; RRAI = X001 & 0x20; RIEN = LMSK ()
    If (!ZCLD (Local0) || X018 || RPER || RRAI || RIEN || RCMD) { Return (Zero) }
    RFLG = 15; LERR = Zero; Return (One)
}

// FWBOOT1. All hardware operations run inside DCTL's serialized D0 generation.
Name (FVER, One)
Name (FTRY, Zero)
Name (FOWN, Zero)
Name (FSTG, Zero) // 1 opening, 2 leased, 3 resetting, 4 halted, 5 starting, 6 running
Name (FCLS, Zero)
Name (FERR, Zero)
Name (FIOC, Ones)
Name (FRST, Ones)
OperationRegion (FRPG, SystemMemory, 0x14404408, 4)
Field (FRPG, DWordAcc, NoLock, Preserve) { FCTL, 32 }
OperationRegion (FRRG, SystemMemory, 0x14404800, 8)
Field (FRRG, DWordAcc, NoLock, Preserve) { FRCO, 32, FRSS, 32 }
Method (FRDW, 1, NotSerialized) { Return (ToInteger (Mid (UROM, Arg0 << 2, 4))) }
// Decode the descriptors bearing on the CR4 and its RAM. Ignore unrelated cores,
// component order, revision labels, extra slave apertures and padding.
Method (FTOP, 0, NotSerialized) {
    Local0 = Zero; Local1 = Zero; Local2 = Zero; Local3 = Zero
    While (Local0 < UCNT) {
        Local4 = FRDW (Local0); Local0++
        If (!(Local4 & One)) { Continue }
        If (Local4 == 0x0F) { Return ((Local3 == One) && (Local2 == 15) && (Local0 == UCNT)) }
        If ((Local4 & 0x0F) == One) {
            If (Local0 >= UCNT) { Return (Zero) }
            Local1 = (((Local4 >> 8) & 0xFFF) == 0x83E)
            Local4 = FRDW (Local0); Local0++
            If ((Local4 & 0xF) != One) { Return (Zero) }
            If (Local1) {
                Local3++
                If ((Local3 != One) || (((Local4 >> 14) & 31) != One)) { Return (Zero) }
            }
            Continue
        }
        If ((Local4 & 6) != 4) { Continue }
        Local5 = Local4 & 0xFFFFF000
        If (Local4 & 8) {
            If (Local0 >= UCNT) { Return (Zero) }
            If (FRDW (Local0)) { Local5 = Ones }
            Local0++
        }
        Local6 = (Local4 >> 4) & 3
        If (Local6 == 3) {
            If (Local0 >= UCNT) { Return (Zero) }
            Local7 = FRDW (Local0); Local0++
            Local6 = Local7 & 0xFFFFF000
            If (Local7 & 8) {
                If (Local0 >= UCNT) { Return (Zero) }
                If (FRDW (Local0)) { Local6 = Ones }
                Local0++
            }
        } Else { Local6 = 0x1000 << Local6 }
        If (!Local1) { Continue }
        If (((Local4 & 0xFC0) == 0xC0) && (Local5 == 0x18102000) && (Local6 == 0x1000)) { Local2 |= One }
        If (((Local4 & 0xFC0) == Zero) && (Local5 == 0x18002000) && (Local6 == 0x1000)) { Local2 |= 2 }
        If (((Local4 & 0xC0) == Zero) && (Local5 == 0x170000) && (Local6 == 0x190000)) { Local2 |= 4 }
        If (((Local4 & 0xC0) == Zero) && !Local5 && (Local6 >= 4) && (Local6 != Ones)) { Local2 |= 8 }
    }
    Return (Zero)
}
Method (FBND, 0, NotSerialized) {
    If (!FOWN || (FOWN != DTOK) || LEXT) { Return (Zero) }
    If (!UOWN ()) { LEXT = One; Return (Zero) }
    If (UBCG) { LEXT = One; Return (Zero) }
    If ((CWND != 0x18102000) || (UCUR != 0x18102000)) { LEXT = One; Return (Zero) }
    Return (One)
}
Method (FCHK, 0, NotSerialized) {
    If (!FBND ()) { Return (Zero) }
    If ((FSTG == 4) || (FSTG == 6)) {
        FIOC = FCTL; If (FIOC == 0xFFFFFFFF) { Return (Zero) }; FRST = FRCO
        If ((FIOC == 0xFFFFFFFF) || (FRST == 0xFFFFFFFF) || (FRST & One)) { Return (Zero) }
        If (FSTG == 4) { Return ((FIOC & 0x23) == 0x21) }
        Return ((FIOC & 0x23) == One)
    }
    Return (FSTG == 2)
}
Method (FIDL, 0, NotSerialized) {
    // Samsung waits on resetstatus before each transition, bounded at 300 us.
    Local0 = Timer
    While (One) {
        If (!FBND ()) { Return (Zero) }
        Local1 = FRSS
        If (!Local1) { Return (One) }
        If ((Local1 == 0xFFFFFFFF) || (Timer - Local0 >= 3000)) { Return (Zero) }
        Stall (1)
    }
    Return (Zero)
}
Method (FRUN, 1, NotSerialized) {
    If (!FCHK ()) { Return (Zero) }
    If (Arg0) { If (FSTG != 2) { Return (Zero) }; FSTG = 3; Local2 = 0x20 }
    Else { If (FSTG != 4) { Return (Zero) }; FSTG = 5; Local2 = Zero }
    If (!FIDL ()) { Return (Zero) }; If (!FBND ()) { Return (Zero) }
    FRCO = One; Stall (10)
    If (!FIDL ()) { Return (Zero) }; If (!FBND ()) { Return (Zero) }; If (FRCO != One) { Return (Zero) }
    FCTL = Local2 | 3; FIOC = FCTL
    If ((FIOC == 0xFFFFFFFF) || ((FIOC & 0x23) != (Local2 | 3))) { Return (Zero) }
    Local0 = Zero
    While (Local0 < 9) {
        If (!FIDL ()) { Return (Zero) }; If (!FBND ()) { Return (Zero) }
        FRST = FRCO
        If (!FRST) { Break }
        If (FRST != One) { Return (Zero) }
        FRCO = Zero
        If (!FIDL ()) { Return (Zero) }
        Local0++
    }
    If (!FBND ()) { Return (Zero) }; If (FRCO) { Return (Zero) }
    FCTL = Local2 | One; FIOC = FCTL; Stall (1)
    If (Arg0) { FSTG = 4 } Else { FSTG = 6 }
    If (!FCHK ()) { If (Arg0) { FSTG = 3 } Else { FSTG = 5 }; Return (Zero) }
    Return (One)
}
// Frozen on completion, in the ACPI namespace even if the Windows driver unloads.
// Header: "RDG2", byte size. All following values are little-endian DWORDs.
Name (RGRP, Buffer (52) { 0x52, 0x44, 0x47, 0x32, 52 })
CreateDWordField (RGRP, 8, RGTK)
CreateDWordField (RGRP, 12, RGST) // 0 unused, 1 in progress, 2 stopped, 3 released
CreateDWordField (RGRP, 16, RGPH)
CreateDWordField (RGRP, 20, RGER)
CreateDWordField (RGRP, 24, RGWR)
CreateDWordField (RGRP, 28, RGSS) // RESETSTATUS
CreateDWordField (RGRP, 32, RGRC) // RESETCTRL
CreateDWordField (RGRP, 36, RGIO) // IOCTRL
CreateDWordField (RGRP, 40, RGNP) // raw samples in last wait
CreateDWordField (RGRP, 44, RGUS) // microseconds in last wait including ownership checks
CreateDWordField (RGRP, 48, RGZR) // observed RESETCTRL clear in release loop/final check

Method (RGNO, 1, NotSerialized) {
    RGER = Arg0; RGST = 2
    Return (Zero)
}

// Test the current port/window owner before MMIO. Timers use ACPI 100 ns units.
// A synchronous ownership check may overrun the budget. Recheck before continuing.
Method (RGLV, 1, NotSerialized) {
    If (!FBND ()) { Return (RGNO (One)) }
    If (Timer - Arg0 >= 10000000) { Return (RGNO (10)) }
    Return (One)
}

// At most 31 reads with 10 us between busy samples, matching KOR12 SPINWAIT.
// The separate 32 ms observation budget includes ownership and MMIO latency.
Method (RGWT, 2, NotSerialized) {
    RGPH = Arg0; Local3 = Zero; Local4 = Zero; Local0 = Timer
    While (One) {
        If (!RGLV (Arg1)) { Local4 = RGER; Break }
        If (Timer - Local0 >= 320000) { Local4 = 9; Break }
        Local1 = FRSS; Local3++
        If (Local1 == 0xFFFFFFFF) { Local4 = 2; Break }
        If (Timer - Arg1 >= 10000000) { Local4 = 10; Break }
        If (Timer - Local0 >= 320000) { Local4 = 9; Break }
        If (!Local1) { Break }
        If (Local3 >= 31) { Local4 = 3; Break }
        Stall (10)
    }
    RGUS = Divide (Timer - Local0, 10); RGNP = Local3
    If (Local3) { RGSS = Local1 } Else { RGSS = Ones }
    If (Local4) { Return (RGNO (Local4)) }
    Return (One)
}

Method (RGGO, 0, NotSerialized) {
    // FOPS checks the live generation, controller state, ownership and FERR.
    // Preserve a completed or failed receipt if called a second time.
    If ((RGTK == DTOK) || !DTOK) { Return (Zero) }
    Local0 = Timer
    RGTK = DTOK; RGST = One; RGPH = One; RGER = Zero; RGWR = Zero
    RGSS = Ones; RGRC = Ones; RGIO = Ones; RGNP = Zero; RGUS = Zero; RGZR = Zero
    If (FSTG != 4) { Return (RGNO (4)) }
    If (!RGLV (Local0)) { Return (Zero) }
    FIOC = FCTL; RGIO = FIOC
    If (FIOC == 0xFFFFFFFF) { Return (RGNO (2)) }
    FRST = FRCO; RGRC = FRST
    If (FRST == 0xFFFFFFFF) { Return (RGNO (2)) }
    If ((FRST & One) || ((FIOC & 0x23) != 0x21)) { Return (RGNO (4)) }

    FSTG = 5
    If (!RGWT (2, Local0)) { Return (Zero) }
    RGPH = 3; If (!RGLV (Local0)) { Return (Zero) }
    FRCO = One; Stall (10)
    If (!RGWT (4, Local0)) { Return (Zero) }
    RGPH = 5; If (!RGLV (Local0)) { Return (Zero) }
    RGRC = FRCO
    If (RGRC == 0xFFFFFFFF) { Return (RGNO (2)) }
    If (RGRC != One) { Return (RGNO (5)) }
    RGPH = 6; If (!RGLV (Local0)) { Return (Zero) }
    FCTL = 3; FIOC = FCTL; RGIO = FIOC
    If (FIOC == 0xFFFFFFFF) { Return (RGNO (2)) }
    If ((FIOC & 0x23) != 3) { Return (RGNO (6)) }

    If (!RGWT (7, Local0)) { Return (Zero) }
    While (RGWR < 9) {
        RGPH = 8; If (!RGLV (Local0)) { Return (Zero) }
        FRST = FRCO; RGRC = FRST
        If (!FRST) { RGZR = One; Break }
        If (FRST == 0xFFFFFFFF) { Return (RGNO (2)) }
        If (FRST != One) { Return (RGNO (5)) }
        // KOR12 reads RESETCTRL first and waits for idle immediately before the write.
        If (!RGWT (13, Local0)) { Return (Zero) }
        FRCO = Zero; RGWR++
        If (!RGWT (9, Local0)) { Return (Zero) }
    }
    RGPH = 10; If (!RGLV (Local0)) { Return (Zero) }
    RGRC = FRCO
    If (RGRC == 0xFFFFFFFF) { Return (RGNO (2)) }
    If (RGRC) {
        If (RGZR && (RGRC & One)) { Return (RGNO (8)) }
        If ((RGRC == One) && (RGWR == 9)) { Return (RGNO (7)) }
        Return (RGNO (5))
    }
    RGZR = One
    RGPH = 11; If (!RGLV (Local0)) { Return (Zero) }
    FCTL = One; FIOC = FCTL; RGIO = FIOC; Stall (1)
    If (FIOC == 0xFFFFFFFF) { Return (RGNO (2)) }
    RGPH = 12; If (!RGLV (Local0)) { Return (Zero) }
    FIOC = FCTL; RGIO = FIOC
    If (FIOC == 0xFFFFFFFF) { Return (RGNO (2)) }
    FRST = FRCO; RGRC = FRST
    If (FRST == 0xFFFFFFFF) { Return (RGNO (2)) }
    If (FRST & One) { Return (RGNO (8)) }
    If ((FIOC & 0x23) != One) { Return (RGNO (6)) }
    FSTG = 6; RGST = 3
    Return (One)
}

Method (FQTN, 0, NotSerialized) {
    If (!FERR) { FERR = 8 }
    Q15F (32); DCON = One; DSTA = 0x80; Return (Zero)
}
Method (FEND, 0, NotSerialized) {
    If (FSTG >= 2) {
        If (!FBND ()) { Return (FQTN ()) }
        If ((FSTG == 4) || (FSTG == 6)) {
            If (!FCHK ()) { Return (FQTN ()) }
        }
    }
    If (LEXT) { Return (FQTN ()) }
    If (!LCLR ()) { Return (FQTN ()) }
    If (!LSTO ()) { Return (FQTN ()) }
    If (!LWND (4)) { Return (FQTN ()) }
    If (UBOW || USOW) { Return (FQTN ()) }
    FOWN = Zero; UCLS = One; FCLS = One
    // The host aperture is closed. A partially completed CR4 transition is
    // not a reusable chipset state; retain the generation until a cold boot.
    If ((FSTG == 3) || (FSTG == 5)) { Return (FQTN ()) }
    Return (DTOK)
}
Method (FOPS, 2, NotSerialized) {
    If ((DSTA != 2) || (Arg1 != DTOK) || DCON || LEXT) { Return (Zero) }
    If (Arg0 == 4) {
        If (FOWN || (FTRY == DTOK) || (QSTA != 3) || (QVID != 0x3353) || (USTG != 5) ||
            (UTOK != DTOK) || !UCLS) { Return (Zero) }
        If (!FTOP ()) { Return (Zero) }
        If (!LSTO ()) { Return (Zero) }
        If (!LWND (4)) { Return (Zero) }
        FTRY = DTOK; FOWN = DTOK; FSTG = One; FCLS = Zero; FERR = Zero
        LPHZ = Zero; LOBS = Zero; LRDS = Zero; UCLS = Zero
        LPRB ()
        If (LOBS && !LEXT) {
            If (UOWN ()) {
                If (UBCG) { LEXT = One }
                ElseIf (CWND != USAV) { LEXT = One }
                Else {
                    UCUR = USAV
                    If (USEL (0x18102000)) {
                        If (FBND ()) { FSTG = 2; Return (DTOK) }
                    }
                }
            }
        }
        FERR = 4; FEND (); Return (Zero)
    }
    If (Arg0 == 8) {
        // Burn an as-yet unexecuted OPEN to fence a lost/timed-out request.
        If (!FOWN) { FTRY = DTOK; FCLS = One; Return (DTOK) }
        If (FOWN != DTOK) { Return (Zero) }
        Return (FEND ())
    }
    If ((FOWN != DTOK) || FERR) { Return (Zero) }
    If (Arg0 == 5) { If (FCHK ()) { Return (DTOK) } }
    If (Arg0 == 6) { If (FRUN (One)) { Return (DTOK) } }
    If (Arg0 == 7) { If (RGGO ()) { Return (DTOK) } }
    FERR = Arg0; Return (Zero)
}

// Two CMU words on the already-owned FSYS1 clock pages. Only read them.
OperationRegion (SGRG, SystemMemory, 0x13C02080, 4)
Field (SGRG, DWordAcc, NoLock, Preserve) { SGRW, 32 }
OperationRegion (SQRQ, SystemMemory, 0x13C03060, 4)
Field (SQRQ, DWordAcc, NoLock, Preserve) { SQRW, 32 }
Name (SGTK, Zero)
Name (SGST, Zero)
Name (SGGV, Zero)
Name (SGQV, Zero)

// Called only through serialized DCTL. FCLS belongs to this boot attempt;
// LSTO checks parental link and root command before sampling the CMU.
Method (SGRD, 1, NotSerialized) {
    If ((DSTA != 2) || (DTOK != Arg0) || DCON || LEXT) { Return (Zero) }
    SGTK = Arg0; SGST = One; SGGV = Zero; SGQV = Zero
    If ((FTRY != DTOK) || FOWN || !FCLS || FERR || (FSTG != 6)) { Return (Zero) }
    SGST = 2
    If (!LSTO ()) { Return (Zero) }
    SGST = 3
    SGGV = SGRW; SGQV = SQRW
    If ((SGGV == 0xFFFFFFFF) || (SGQV == 0xFFFFFFFF)) { Return (Zero) }
    // Mirror the KOR12 CAL gate predicate. SGQV is diagnostic, not an ACK.
    SGST = 4
    If (SGGV & 0x100000) {
        If (!(SGGV & 0x200000)) { Return (Zero) }
    } ElseIf (SGGV & 0x10000000) { Return (Zero) }
    SGST = 5
    Return (DTOK)
}

// Serialized by DCTL. A single posted DMA generation cannot be recycled on restart.
Name (TGOW, Zero)
Name (TGTR, Zero)
Name (TGIE, Zero)
Name (TGON, Zero)
Name (TGST, Zero)
Name (TGRT, Zero)
OperationRegion (TGSR, SystemMemory, 0x13C20000, 0x10)
Field (TGSR, DWordAcc, NoLock, Preserve) { TGCT, 32, Offset (0x0C), TGPP, 32 }

Name (Q15B, Buffer (64) { 0x51,0x4A,0x31,0x35,64 })
Name (Q15S, Buffer (64) {})
Name (Q15O, Zero)
Name (Q15A, Zero)
CreateDWordField (Q15B, 8, XQ02)
CreateDWordField (Q15B, 12, XQ03)
CreateDWordField (Q15B, 16, XQ04)
CreateDWordField (Q15B, 20, XQ05)
CreateDWordField (Q15B, 24, XQ06)
CreateDWordField (Q15B, 28, XQ07)
CreateDWordField (Q15B, 32, XQ08)
CreateDWordField (Q15B, 36, XQ09)
CreateDWordField (Q15B, 40, XQ0A)
CreateDWordField (Q15B, 44, XQ0B)
CreateDWordField (Q15B, 48, XQ0C)
CreateDWordField (Q15B, 52, XQ0D)
CreateDWordField (Q15B, 56, XQ0E)
CreateDWordField (Q15B, 60, XQ0F)
Method (Q15F, 1, NotSerialized) {
    If (!XQ04) {
        XQ05 = Q15O; XQ06 = Q15A; XQ07 = DHWM; XQ08 = DTOK; XQ09 = DSTA
        XQ0A = TGOW; XQ0B = TGST; XQ0C = TGON; XQ0D = TGIE; XQ0E = FOWN; XQ0F = DERR
        XQ04 = Arg0
    }
}
Method (TGNO, 1, NotSerialized) {
    Q15F (Arg0); DCON = One; DSTA = 0x80; TGST = 0x80
    Return (Zero)
}

Method (TGBD, 0, NotSerialized) {
    If (!TGOW || (TGOW != DTOK) || DCON || LEXT || (DSTA != 2)) { Return (Zero) }
    If (!K104 ()) { Return (Zero) }
    If (!LEOW ()) { Return (Zero) }
    Return ((RWIN == 0x14401400) && (EB00 == 0x14400004) && !EB01 &&
            (EB02 == 0x14000004) && !EB03 && !UBCG)
}

Method (TGOP, 2, NotSerialized) {
    If ((Arg1 != DTOK) || !DTOK || (DSTA != 2) || DCON || LEXT) { Return (Zero) }
    If (Arg0 == 10) {
        If (TGOW || (TGTR == DTOK) || (SGTK != DTOK) || (SGST != 5)) { Return (Zero) }
        If (!SGRD (Arg1)) { Return (Zero) }
        If (!LWND (4)) { Return (Zero) }
        TGTR = DTOK; TGOW = DTOK; TGIE = Zero; TGON = Zero; TGST = One
        LPHZ = Zero; LOBS = Zero; LRDS = Zero
        LPRB ()
        If (LOBS && !LEXT) {
            If (TGBD ()) { TGST = 2; Return (DTOK) }
        }
        Return (TGNO (1))
    }
    If ((TGOW != DTOK) || (TGST < 2)) { Return (Zero) }
    If (Arg0 == 16) { Return (TGNO (2)) }
    If (!TGBD ()) { Return (Zero) }
    If (Arg0 == 11) { Return (DTOK) }
    If (Arg0 == 12) {
        If ((K117 == 2) && (K118 == 2) && !TGIE) { Return (DTOK) }
        Return (Zero)
    }
    If (Arg0 == 13) {
        If ((TGST != 2) || TGON || TGIE || (K117 != 2) || (K118 != 2)) { Return (Zero) }
        If (TGCT != 5) { Return (Zero) }
        TGRT = TGPP
        If (!TGRT || (TGRT == 0xFFFFFFFF) || (TGRT & 0x3F)) { Return (Zero) }
        // Both the endpoint and root command words start with MSE only.
        K117 = 6; RCMD = 6
        If (!TGBD ()) { Return (TGNO (3)) }
        If ((TGCT != 5) || (TGPP != TGRT)) { Return (TGNO (4)) }
        TGIE = 0x55; IQF3 = TGIE
        If (!TGBD ()) { Return (TGNO (5)) }
        K118 = 6; TGON = One; ECMD = 6
        If (!TGBD ()) { Return (TGNO (6)) }
        TGST = 3; Return (DTOK)
    }
    If (Arg0 == 14) {
        If (K118 == 6) { K118 = 2; ECMD = 2; If (!TGBD ()) { Return (TGNO (7)) } }
        If (K117 == 6) { K117 = 2; RCMD = 2; If (!TGBD ()) { Return (TGNO (8)) } }
        If (TGIE) { TGIE = Zero; IQF3 = Zero; If (!TGBD ()) { Return (TGNO (9)) } }
        Return (DTOK)
    }
    If (Arg0 == 15) {
        If (TGON || TGIE || (K117 != 2) || (K118 != 2)) { Return (Zero) }
        If (!LCLR ()) { Return (TGNO (10)) }
        If (!LSTO ()) { Return (TGNO (11)) }
        If (!LWND (4)) { Return (TGNO (12)) }
        TGOW = Zero; TGST = 4; Return (DTOK)
    }
    Return (Zero)
}

Name (JBUF, Buffer (96) {0x4A,0x52,0x31,0x34,96})
Name (JREJ, Zero)
CreateDWordField (JBUF, 0, J000)
CreateDWordField (JBUF, 4, J001)
CreateDWordField (JBUF, 8, J002)
CreateDWordField (JBUF, 12, J003)
CreateDWordField (JBUF, 16, J004)
CreateDWordField (JBUF, 20, J005)
CreateDWordField (JBUF, 24, J006)
CreateDWordField (JBUF, 28, J007)
CreateDWordField (JBUF, 32, J008)
CreateDWordField (JBUF, 36, J009)
CreateDWordField (JBUF, 40, J00A)
CreateDWordField (JBUF, 44, J00B)
CreateDWordField (JBUF, 48, J00C)
CreateDWordField (JBUF, 52, J00D)
CreateDWordField (JBUF, 56, J00E)
CreateDWordField (JBUF, 60, J00F)
CreateDWordField (JBUF, 64, J010)
CreateDWordField (JBUF, 68, J011)
CreateDWordField (JBUF, 72, J012)
CreateDWordField (JBUF, 76, J013)
CreateDWordField (JBUF, 80, J014)
CreateDWordField (JBUF, 84, J015)
CreateDWordField (JBUF, 88, J016)
CreateDWordField (JBUF, 92, J017)
Name (V003, Zero)
Name (V004, Zero)
Name (V005, Zero)
Name (V006, Zero)
Name (V007, Zero)
Name (V008, Zero)
Name (V009, Zero)
Name (V00A, Zero)
Name (V00B, Zero)
Name (V00C, Zero)
Name (V00D, Zero)
Name (V00E, Zero)
Method (DCOR, 2, NotSerialized) {
    If (!Arg0) { Return (DHWM) }
    If ((ObjectType (Arg1) != One) || (!Arg1) || (Arg1 > 0xFFFFFFFF)) { If (Arg0 == One) { JREJ = One }; Return (Zero) }
    If (DSTA == 0x80) { If (Arg0 == One) { JREJ = 2 }; Return (Zero) }
    If ((Arg0 >= 10) && (Arg0 <= 16)) { Return (TGOP (Arg0, Arg1)) }
    If (TGOW) { If (Arg0 == One) { JREJ = 3 }; Return (Zero) }
    If (Arg0 == 9) { Return (SGRD (Arg1)) }
    If ((Arg0 >= 4) && (Arg0 <= 8)) { Return (FOPS (Arg0, Arg1)) }
    If ((Arg0 == 2) || (Arg0 == 3)) {
        If ((DSTA == 2) && (DTOK == Arg1)) {
            If (FOWN) { If (FOWN != DTOK) { Return (Zero) }; If (!FEND ()) { Return (Zero) } }
            DSTA = 3; DERR = 0x21
            If (Arg0 == 3) {
                ZTOK = Arg1; ZSTG = Zero; ZERR = Zero
                ZACK = 0xFFFFFFFF; ZL23 = 0xFFFFFFFF; ZEND = 0xFFFFFFFF; ZENA = 0xFFFFFFFF
                ZACN = Zero; ZLCN = Zero
            }
            YTOK = Arg1; YWHO = Arg0; YLNK = 0xFFFFFFFF
            YWAI = Zero; YENA = 0xFFFFFFFF; YSTA = One
            RFLG = Zero; RTOK = Zero
            If (!LEXI ()) { LSTA = 0x80; DCON = One; Q15F (40); DSTA = 0x80; Return (Zero) }
            If (!DDBI ()) { DCON = One; Q15F (41); DSTA = 0x80; Return (Zero) }
            DERR = 0x22
            If (!DUND ()) { Q15F (42); DSTA = 0x80; Return (Zero) }
            RBAK = DBAK; RFLG |= 0x10; RWHO = Arg0; RVID = LVID; RCHP = LCHP; RTOK = Arg1
            LSTA = 4
            DREL++; DWHO = Arg0; DLAS = Arg1; DTOK = Zero; DSTA = 4; DERR = Zero
            Return (Arg1)
        }
        If (DTOK || ((DSTA != Zero) && (DSTA != 4))) { Return (Zero) }
        If (DLAS == Arg1) {
            If ((Arg0 == 2) || (DWHO == 3)) { Return (Arg1) }; Return (Zero)
        }
        If (Arg0 == 3) { Return (Zero) }
        If (DCAN == Arg1) { Return (Arg1) }
        // Cancellation can run before a delayed DENT. Burn its unique cookie.
        If ((DHWM < 0xFFFFFFFF) && (Arg1 == (DHWM + One))) { DHWM = Arg1; DCAN = Arg1; Return (Arg1) }
        Return (Zero)
    }
    If (Arg0 != One) { Return (Zero) }
    If ((DSTA == 2) && (DTOK == Arg1)) { Return (Arg1) }
    If (DTOK) { JREJ = 4; Return (Zero) }
    If ((DSTA != Zero) && (DSTA != 4)) { JREJ = 5; Return (Zero) }
    If (DHWM == 0xFFFFFFFF) { JREJ = 6; Return (Zero) }
    If (Arg1 != (DHWM + One)) { JREJ = 7; Return (Zero) }
    DHWM = Arg1; DSTA = One; DTOK = Arg1
    DDEP = Zero; DCON = Zero; DOLD = Zero; DNEW = Zero; DCHG = Zero; DBAK = Zero
    DWIN = Zero; DVPT = 0xFFFFFFFF; DRCO = 0xFFFFFFFF; DECO = 0xFFFFFFFF; DIEN = 0xFFFFFFFF
    If (!DREQ ()) { JREJ = 8
        If (DCON) { Q15F (43); DSTA = 0x80; Return (Zero) }
        If (DDEP) { If (!DUND ()) { Q15F (44); DSTA = 0x80; Return (Zero) } }
        DTOK = Zero; DCAN = Arg1; DSTA = 4; Return (Zero)
    }
    If (!LUPP ()) { JREJ = 9
        If (!DCON) { If (!LRET ()) { DCON = One } }
        If (!DCON) { If (!DDBI ()) { DCON = One } }
        If (!DCON) { If (!DUND ()) { DCON = One } }
        If (DCON) { LSTA = 0x80; Q15F (45); DSTA = 0x80; Return (Zero) }
        LSTA = 4; DTOK = Zero; DCAN = Arg1; DSTA = 4; Return (Zero)
    }
    DSTA = 2; DERR = Zero; Return (Arg1)
}


Name (Q16B, Buffer (64) { 0x51,0x54,0x31,0x36,64 })
Name (Q16E, Buffer (64) { 0x51,0x54,0x31,0x36,64 })
Name (Q16S, Buffer (64) {})
CreateDWordField (Q16B, 8, X602)
CreateDWordField (Q16B, 12, X603)
CreateDWordField (Q16B, 16, X604)
CreateDWordField (Q16B, 20, X605)
CreateDWordField (Q16B, 24, X606)
CreateDWordField (Q16B, 28, X607)
CreateDWordField (Q16B, 32, X608)
CreateDWordField (Q16B, 36, X609)
CreateDWordField (Q16B, 40, X60A)
CreateDWordField (Q16B, 44, X60B)
CreateDWordField (Q16B, 48, X60C)
CreateDWordField (Q16B, 52, X60D)
CreateDWordField (Q16B, 56, X60E)
Method (DCTL, 2, Serialized) {
    If (Arg0 == 19) {
        If ((ObjectType (Arg1) == One) && Arg1 && (Arg1 == J002)) {
            Return (Mid (Q16S, Zero, SizeOf (Q16S)))
        }
        Return (Zero)
    }
    If (Arg0 == 18) {
        If ((ObjectType (Arg1) == One) && Arg1 && (Arg1 == J002)) {
            Return (Mid (Q15S, Zero, SizeOf (Q15S)))
        }
        Return (Zero)
    }
    If (Arg0 != 17) {
        Q15O = Arg0
        If (ObjectType (Arg1) == One) { Q15A = Arg1 } Else { Q15A = Zero }
    }
    If (Arg0 == 17) {
        If ((ObjectType (Arg1) == One) && Arg1 && (Arg1 == J002)) {
            Return (Mid (JBUF, Zero, SizeOf (JBUF)))
        }
        Return (Zero)
    }
    If (Arg0 == One) {
        If (ObjectType (Arg1) == One) { J002 = Arg1 } Else { J002 = Zero }
            J003 = V003
            J004 = V004
            J005 = V005
            J006 = V006
            J007 = V007
            J008 = V008
            J009 = V009
            J00A = V00A
            J00B = V00B
            J00C = V00C
            J00D = V00D
            J00E = V00E
        J00F = DHWM; J010 = DTOK; J011 = DSTA; J012 = FOWN; J013 = TGOW
        JREJ = Zero
        If ((XQ04 == 2) && X603 && (X603 == DTOK) && (X603 == DHWM) &&
            (X603 == XQ08) && (X603 == XQ06) && (DHWM < 0xFFFFFFFF) &&
            (J002 == (DHWM + One))) {
            X602 = J002; X604 = 2
            Q16S = Mid (Q16B, Zero, SizeOf (Q16B))
        } Else {
            Q16S = Mid (Q16E, Zero, SizeOf (Q16E))
            Q16S [8] = J002 & 0xFF
            Q16S [9] = (J002 >> 8) & 0xFF
            Q16S [10] = (J002 >> 16) & 0xFF
            Q16S [11] = (J002 >> 24) & 0xFF
        }
        XQ02 = J002; XQ03 = XQ04
        Local0 = DCOR (Arg0, Arg1)
        Q15S = Mid (Q15B, Zero, SizeOf (Q15B))
        J014 = JREJ; J015 = Local0; J016 = DSTA; J017 = DERR
        Return (Local0)
    }
    If ((Arg0 == 2) || (Arg0 == 3)) {
        V003 = Arg0
        If (ObjectType (Arg1) == One) { V004 = Arg1 } Else { V004 = Zero }
        V006 = DSTA; V008 = DTOK; V00A = DHWM; V00D = FOWN; V00E = TGOW
        Local0 = DCOR (Arg0, Arg1)
        V005 = Local0; V007 = DSTA; V009 = DTOK; V00B = DHWM; V00C = DERR
        Return (Local0)
    }
    If ((Arg0 >= 10) && (Arg0 <= 16)) {
        Local1 = Zero
        If ((ObjectType (Arg1) == One) && Arg1 && (Arg1 == DTOK) &&
            (DTOK == DHWM) && (DSTA == 2) && !DCON && !XQ04) {
            Local1 = One
            If (X603 != Arg1) {
                X603 = Arg1
                X604 = Zero
                X605 = Zero
                X606 = Zero
                X607 = Zero
                X608 = Zero
                X609 = Zero
                X60A = Zero
                X60B = Zero
                X60C = Zero
                X60D = Zero
                X60E = Zero
            }
        }
        Local0 = DCOR (Arg0, Arg1)
        If (Local1) {
            If (Arg0 == 10) {
                If (X605 < 0xFFFFFFFF) { X605++ }
                X606 = Local0
            }
            If (Arg0 == 13) {
                If (X607 < 0xFFFFFFFF) { X607++ }
                X608 = Local0
            }
            If (Arg0 == 14) {
                If (X609 < 0xFFFFFFFF) { X609++ }
                X60A = Local0
            }
            If (Arg0 == 12) {
                If (X60B < 0xFFFFFFFF) { X60B++ }
                X60C = Local0
            }
            If (Arg0 == 15) {
                If (X60D < 0xFFFFFFFF) { X60D++ }
                X60E = Local0
            }
        }
        Return (Local0)
    }
    Return (DCOR (Arg0, Arg1))
}
 Method (_STA, 0, NotSerialized) { If (WENA == One) { Return (0x0F) } Return (Zero) }
 Method (JGET, 1, NotSerialized) { Return (ToInteger (Mid (WJRN, Arg0, 4))) }
 Method (FGET, 1, NotSerialized) { Return (ToInteger (Mid (WDAT, Arg0, 4))) }
 Method (_INI, 0, Serialized) {
  If ((WENA != One) || (WSTA != Zero)) { Return }
  WSTA = One
  WSTP = One
  If ((FGET (0) != 0x31484357) || (FGET (4) != 6) || (FGET (8) != 64) || (FGET (12) != 2)) { WSTA = 0x80; Return }
  WFID = FGET (16); WFCM = FGET (20); WCLS = FGET (24); WSUB = FGET (28)
  If ((WFID != 0x447514E4) || ((WFCM & 0xF900FFFF) != 0) || (WCLS != 0x02800005) || (WSUB != 0x437514E4)) { WSTA = 0x80; Return }
  If (((FGET (32) & 31) != 0x11) || (((FGET (36) >> 16) & 0xBFF) != 0x11) || (FGET (52) != 7) || (FGET (56) != 0x31484357) || (FGET (60) != 0)) { WSTA = 0x80; Return }
  If ((FGET (40) == 0xFFFFFFFF) || (FGET (44) == 0xFFFFFFFF) || (FGET (48) == 0xFFFFFFFF) || ((FGET (44) & 0xF6) != 4) || ((FGET (40) ^ FGET (44)) & 0x1000) || ((FGET (44) ^ FGET (48)) & 0xFE) || ((FGET (48) & 0x1000) == 0)) { WSTA = 0x80; Return }
  WSTP = 0x10; Local0 = JGET (0); Local1 = JGET (4)
  If ((Local0 & ~0x4) || (Local1 != 0x4)) { WSTA = 0x80; Return }
  If (Local0 != Zero) { WSTA = 0x80; Return }
  WSTP = 0x11; Local0 = JGET (8); Local1 = JGET (12)
  If ((Local0 & ~0x20) || (Local1 != 0x20)) { WSTA = 0x80; Return }
  If (Local0 != Zero) { WSTA = 0x80; Return }
  WSTP = 0x12; Local0 = JGET (16); Local1 = JGET (20)
  If ((Local0 & ~0xF) || (Local1 != 0x3)) { WSTA = 0x80; Return }
  WSTP = 0x13; Local0 = JGET (24); Local1 = JGET (28)
  If ((Local0 & ~0xF0F) || (Local1 != 0x303)) { WSTA = 0x80; Return }
  WSTP = 0x14; Local0 = JGET (32); Local1 = JGET (36)
  If ((Local0 & ~0xF00000) || (Local1 != 0x0)) { WSTA = 0x80; Return }
  WSTP = 0x15; Local0 = JGET (40); Local1 = JGET (44)
  If ((Local0 & ~0xF00000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x16; Local0 = JGET (48); Local1 = JGET (52)
  If ((Local0 & ~0xF0F) || (Local1 != 0x102)) { WSTA = 0x80; Return }
  WSTP = 0x17; Local0 = JGET (56); Local1 = JGET (60)
  If ((Local0 & ~0xF00000) || (Local1 != 0x100000)) { WSTA = 0x80; Return }
  WSTP = 0x18; Local0 = JGET (64); Local1 = JGET (68)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x19; Local0 = JGET (72); Local1 = JGET (76)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x1A; Local0 = JGET (80); Local1 = JGET (84)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x1B; Local0 = JGET (88); Local1 = JGET (92)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x1C; Local0 = JGET (96); Local1 = JGET (100)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x1D; Local0 = JGET (104); Local1 = JGET (108)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x1E; Local0 = JGET (112); Local1 = JGET (116)
  If ((Local0 & ~0x300000) || (Local1 != 0x300000)) { WSTA = 0x80; Return }
  WSTP = 0x1F; Local0 = JGET (120); Local1 = JGET (124)
  If ((Local0 & ~0x3) || (Local1 != 0x3)) { WSTA = 0x80; Return }
  WSTP = 0x20; Local0 = JGET (128); Local1 = JGET (132)
  If ((Local0 & ~0x3) || (Local1 != 0x3)) { WSTA = 0x80; Return }
  WSTP = 0x21; Local0 = JGET (136); Local1 = JGET (140)
  If ((Local0 & ~0x3) || (Local1 != 0x3)) { WSTA = 0x80; Return }
  WSTP = 0x22; Local0 = JGET (144); Local1 = JGET (148)
  If ((Local0 & ~0x3) || (Local1 != 0x3)) { WSTA = 0x80; Return }
  WSTP = 0x23; Local0 = JGET (152); Local1 = JGET (156)
  If ((Local0 & ~0x3) || (Local1 != 0x3)) { WSTA = 0x80; Return }
  WSTP = 0x24; Local0 = JGET (160); Local1 = JGET (164)
  If ((Local0 & ~0x1) || (Local1 != 0x1)) { WSTA = 0x80; Return }
  WSTP = 0x25; Local0 = JGET (168); Local1 = JGET (172)
  If ((Local0 & ~0x8) || (Local1 != 0x0)) { WSTA = 0x80; Return }
  WSTP = 0x26; Local0 = JGET (176); Local1 = JGET (180)
  If ((Local0 & ~0x2) || (Local1 != 0x2)) { WSTA = 0x80; Return }
  WSTP = 0x27; Local0 = JGET (184); Local1 = JGET (188)
  If ((Local0 & ~0xFE) || (Local1 != (FGET (44) & 0xFE))) { WSTA = 0x80; Return }
  WSTP = 0x28; Local0 = JGET (192); Local1 = JGET (196)
  If ((Local0 & ~0x1000) || (Local1 != 0x1000)) { WSTA = 0x80; Return }
  WSTP = 0x30; Local0 = X000
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != JGET (4))) { WSTA = 0x80; Return }
  WSTP = 0x31; Local0 = X001
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != JGET (12))) { WSTA = 0x80; Return }
  WSTP = 0x32; Local0 = X002
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF) != JGET (20))) { WSTA = 0x80; Return }
  WSTP = 0x33; Local0 = X003
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (28))) { WSTA = 0x80; Return }
  WSTP = 0x34; Local0 = X004
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (36))) { WSTA = 0x80; Return }
  WSTP = 0x35; Local0 = X005
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (44))) { WSTA = 0x80; Return }
  WSTP = 0x36; Local0 = X006
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (52))) { WSTA = 0x80; Return }
  WSTP = 0x37; Local0 = X007
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (60))) { WSTA = 0x80; Return }
  WSTP = 0x38; Local0 = X008
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (68))) { WSTA = 0x80; Return }
  WSTP = 0x39; Local0 = X009
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (76))) { WSTA = 0x80; Return }
  WSTP = 0x3A; Local0 = X00A
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (84))) { WSTA = 0x80; Return }
  WSTP = 0x3B; Local0 = X00B
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (92))) { WSTA = 0x80; Return }
  WSTP = 0x3C; Local0 = X00C
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (100))) { WSTA = 0x80; Return }
  WSTP = 0x3D; Local0 = X00D
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (108))) { WSTA = 0x80; Return }
  WSTP = 0x3E; Local0 = X00E
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (116))) { WSTA = 0x80; Return }
  WSTP = 0x3F; Local0 = X00F
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (124))) { WSTA = 0x80; Return }
  WSTP = 0x40; Local0 = X010
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (132))) { WSTA = 0x80; Return }
  WSTP = 0x41; Local0 = X011
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (140))) { WSTA = 0x80; Return }
  WSTP = 0x42; Local0 = X012
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (148))) { WSTA = 0x80; Return }
  WSTP = 0x43; Local0 = X013
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (156))) { WSTA = 0x80; Return }
  WSTP = 0x44; Local0 = X014
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1) != JGET (164))) { WSTA = 0x80; Return }
  WSTP = 0x45; Local0 = X015
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x8) != JGET (172))) { WSTA = 0x80; Return }
  WSTP = 0x46; Local0 = X016
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x2) != JGET (180))) { WSTA = 0x80; Return }
  WSTP = 0x47; Local0 = X017
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFE) != JGET (188))) { WSTA = 0x80; Return }
  WSTP = 0x48; Local0 = X017
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1000) != JGET (196))) { WSTA = 0x80; Return }
  WSTP = 0x50; Local0 = X018
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0x1)) { WSTA = 0x80; Return }
  WSTP = 0x51; Local0 = X019
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0x1)) { WSTA = 0x80; Return }
  WSTP = 0x52; Local0 = X01A
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0x7E)) { WSTA = 0x80; Return }
  WSTP = 0x53; Local0 = X01B
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0xC0)) { WSTA = 0x80; Return }
  WSTP = 0x54; Local0 = X01C
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x40) != 0x0)) { WSTA = 0x80; Return }
  WSTP = 0x55; Local0 = X01D
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x80) != 0x0)) { WSTA = 0x80; Return }
  WSTP = 0x56; Local0 = X020
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x7) != 0x0)) { WSTA = 0x80; Return }
  WSTA = 2; WSTP = 0x60
  WLTS = X01E; WLNK = X01F; WCMD = X020; Local1 = X021
  If ((WLTS == 0xFFFFFFFF) || (WLNK == 0xFFFFFFFF) || (WCMD == 0xFFFFFFFF) || (Local1 == 0xFFFFFFFF) || (WCMD & 7)) { WSTA = 0x80; Return }
  If (((WLTS & 31) == 0x11) && (((WLNK >> 16) & 0xBFF) == 0x11) && (((Local1 & 0x100000) == 0) || ((WLNK & 0x20000000) != 0))) { WRSL = One }
  If (WRSL == One) {
   BPRB ()
   If (CCON || COWN) { BEXT = One; BCLN = 0x80; WSTA = 0x82; Return }
   If (!BCLR ()) { BCLN = 0x80; WSTA = 0x82; Return }
   BCLN = One
   If ((BPHZ == 5) && !BEXT) { BRST = One }
   If (BEXT) { WSTA = 0x83; Return }
  }
  WSTA = 3
  WSTP = 0x70; Local0 = X018
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0x1)) { WSTA = 0x81; Return }
  Local2 = 0x0
  If ((Local0 & 0xFFFFFFFF) != Local2) {
   X018 = ((Local0 & ~0xFFFFFFFF) | Local2)
   Local0 = X018
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x71; Local0 = X000
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != 0x4)) { WSTA = 0x81; Return }
  Local2 = 0x0
  If ((Local0 & 0x4) != Local2) {
   X000 = ((Local0 & ~0x4) | Local2)
   Local0 = X000
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x72; Local0 = X017
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1000) != JGET (196))) { WSTA = 0x81; Return }
  Local2 = JGET (192)
  If ((Local0 & 0x1000) != Local2) {
   X017 = ((Local0 & ~0x1000) | Local2)
   Local0 = X017
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x73; Local0 = X017
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFE) != JGET (188))) { WSTA = 0x81; Return }
  Local2 = JGET (184)
  If ((Local0 & 0xFE) != Local2) {
   X017 = ((Local0 & ~0xFE) | Local2)
   Local0 = X017
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFE) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x74; Local0 = X016
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x2) != JGET (180))) { WSTA = 0x81; Return }
  Local2 = JGET (176)
  If ((Local0 & 0x2) != Local2) {
   X016 = ((Local0 & ~0x2) | Local2)
   Local0 = X016
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x2) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x75; Local0 = X001
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != 0x20)) { WSTA = 0x81; Return }
  Local2 = 0x0
  If ((Local0 & 0x20) != Local2) {
   X001 = ((Local0 & ~0x20) | Local2)
   Local0 = X001
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x76; Local0 = X01A
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0x7E)) { WSTA = 0x81; Return }
  Local2 = 0xFE
  If ((Local0 & 0xFFFFFFFF) != Local2) {
   X01A = ((Local0 & ~0xFFFFFFFF) | Local2)
   Local0 = X01A
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x77; Local0 = X01B
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0xC0)) { WSTA = 0x81; Return }
  Local2 = 0xC1
  If ((Local0 & 0xFFFFFFFF) != Local2) {
   X01B = ((Local0 & ~0xFFFFFFFF) | Local2)
   Local0 = X01B
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x78; Local0 = X01C
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x40) != 0x0)) { WSTA = 0x81; Return }
  Local2 = 0x40
  If ((Local0 & 0x40) != Local2) {
   X01C = ((Local0 & ~0x40) | Local2)
   Local0 = X01C
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x40) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x79; Local0 = X01D
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x80) != 0x0)) { WSTA = 0x81; Return }
  Local2 = 0x80
  If ((Local0 & 0x80) != Local2) {
   X01D = ((Local0 & ~0x80) | Local2)
   Local0 = X01D
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x80) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x7A; Local0 = X019
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != 0x1)) { WSTA = 0x81; Return }
  Local2 = 0x0
  If ((Local0 & 0xFFFFFFFF) != Local2) {
   X019 = ((Local0 & ~0xFFFFFFFF) | Local2)
   Local0 = X019
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xFFFFFFFF) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x7B; Local0 = X015
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x8) != JGET (172))) { WSTA = 0x81; Return }
  Local2 = JGET (168)
  If ((Local0 & 0x8) != Local2) {
   X015 = ((Local0 & ~0x8) | Local2)
   Local0 = X015
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x8) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x7C; Local0 = X014
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1) != JGET (164))) { WSTA = 0x81; Return }
  Local2 = JGET (160)
  If ((Local0 & 0x1) != Local2) {
   X014 = ((Local0 & ~0x1) | Local2)
   Local0 = X014
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x1) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x7D; Local0 = X013
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (156))) { WSTA = 0x81; Return }
  Local2 = JGET (152)
  If ((Local0 & 0x3) != Local2) {
   X013 = ((Local0 & ~0x3) | Local2)
   Local0 = X013
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x7E; Local0 = X012
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (148))) { WSTA = 0x81; Return }
  Local2 = JGET (144)
  If ((Local0 & 0x3) != Local2) {
   X012 = ((Local0 & ~0x3) | Local2)
   Local0 = X012
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x7F; Local0 = X011
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (140))) { WSTA = 0x81; Return }
  Local2 = JGET (136)
  If ((Local0 & 0x3) != Local2) {
   X011 = ((Local0 & ~0x3) | Local2)
   Local0 = X011
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x80; Local0 = X010
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (132))) { WSTA = 0x81; Return }
  Local2 = JGET (128)
  If ((Local0 & 0x3) != Local2) {
   X010 = ((Local0 & ~0x3) | Local2)
   Local0 = X010
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x81; Local0 = X00F
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != JGET (124))) { WSTA = 0x81; Return }
  Local2 = JGET (120)
  If ((Local0 & 0x3) != Local2) {
   X00F = ((Local0 & ~0x3) | Local2)
   Local0 = X00F
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x3) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x82; Local0 = X00E
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (116))) { WSTA = 0x81; Return }
  Local2 = JGET (112)
  If ((Local0 & 0x300000) != Local2) {
   X00E = ((Local0 & ~0x300000) | Local2)
   Local0 = X00E
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x83; Local0 = X00D
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (108))) { WSTA = 0x81; Return }
  Local2 = JGET (104)
  If ((Local0 & 0x300000) != Local2) {
   X00D = ((Local0 & ~0x300000) | Local2)
   Local0 = X00D
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x84; Local0 = X00C
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (100))) { WSTA = 0x81; Return }
  Local2 = JGET (96)
  If ((Local0 & 0x300000) != Local2) {
   X00C = ((Local0 & ~0x300000) | Local2)
   Local0 = X00C
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x85; Local0 = X00B
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (92))) { WSTA = 0x81; Return }
  Local2 = JGET (88)
  If ((Local0 & 0x300000) != Local2) {
   X00B = ((Local0 & ~0x300000) | Local2)
   Local0 = X00B
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x86; Local0 = X00A
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (84))) { WSTA = 0x81; Return }
  Local2 = JGET (80)
  If ((Local0 & 0x300000) != Local2) {
   X00A = ((Local0 & ~0x300000) | Local2)
   Local0 = X00A
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x87; Local0 = X009
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (76))) { WSTA = 0x81; Return }
  Local2 = JGET (72)
  If ((Local0 & 0x300000) != Local2) {
   X009 = ((Local0 & ~0x300000) | Local2)
   Local0 = X009
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x88; Local0 = X008
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != JGET (68))) { WSTA = 0x81; Return }
  Local2 = JGET (64)
  If ((Local0 & 0x300000) != Local2) {
   X008 = ((Local0 & ~0x300000) | Local2)
   Local0 = X008
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x300000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x89; Local0 = X007
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (60))) { WSTA = 0x81; Return }
  Local2 = JGET (56)
  If ((Local0 & 0xF00000) != Local2) {
   X007 = ((Local0 & ~0xF00000) | Local2)
   Local0 = X007
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x8A; Local0 = X006
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (52))) { WSTA = 0x81; Return }
  Local2 = JGET (48)
  If ((Local0 & 0xF0F) != Local2) {
   X006 = ((Local0 & ~0xF0F) | Local2)
   Local0 = X006
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x8B; Local0 = X005
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (44))) { WSTA = 0x81; Return }
  Local2 = JGET (40)
  If ((Local0 & 0xF00000) != Local2) {
   X005 = ((Local0 & ~0xF00000) | Local2)
   Local0 = X005
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x8C; Local0 = X004
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != JGET (36))) { WSTA = 0x81; Return }
  Local2 = JGET (32)
  If ((Local0 & 0xF00000) != Local2) {
   X004 = ((Local0 & ~0xF00000) | Local2)
   Local0 = X004
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF00000) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x8D; Local0 = X003
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != JGET (28))) { WSTA = 0x81; Return }
  Local2 = JGET (24)
  If ((Local0 & 0xF0F) != Local2) {
   X003 = ((Local0 & ~0xF0F) | Local2)
   Local0 = X003
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF0F) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x8E; Local0 = X002
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF) != JGET (20))) { WSTA = 0x81; Return }
  Local2 = JGET (16)
  If ((Local0 & 0xF) != Local2) {
   X002 = ((Local0 & ~0xF) | Local2)
   Local0 = X002
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0xF) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x8F; Local0 = X001
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != 0x0)) { WSTA = 0x81; Return }
  Local2 = JGET (8)
  If ((Local0 & 0x20) != Local2) {
   X001 = ((Local0 & ~0x20) | Local2)
   Local0 = X001
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x20) != Local2)) { WSTA = 0x81; Return }
  }
  WSTP = 0x90; Local0 = X000
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != 0x0)) { WSTA = 0x81; Return }
  Local2 = JGET (0)
  If ((Local0 & 0x4) != Local2) {
   X000 = ((Local0 & ~0x4) | Local2)
   Local0 = X000
  If ((Local0 == 0xFFFFFFFF) || ((Local0 & 0x4) != Local2)) { WSTA = 0x81; Return }
  }
  WRSL |= 2; WSTP = Zero; WSTA = 4; QPAR ()
 }
}
// The installed D0IRQ1 driver acquires the port through DENT. WENA is
// patched only for a CRC-validated retained journal. _STA uses immutable
// boot identity, so WTR0 enumeration does not depend on sibling _INI order.
Device (WTR0) {
    Name (_HID, "N97W0005")
    Name (_UID, Zero)
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0x14400000, 0x00010000)
        Memory32Fixed (ReadWrite, 0x14000000, 0x00400000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 285 }
        Memory32Fixed (ReadWrite, 0x13C20000, 0x9000)
        Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 295 }
        Memory32Fixed (ReadWrite, 0x13ED0000, 0x10)
        Memory32Fixed (ReadOnly, 0x13ED0074, 4)
    })
    Method (MCID, 0, NotSerialized) {
        If (\_SB.WFI0.QSTA != 3) { Return (Zero) }
        Return (\_SB.WFI0.QVID)
    }
    Method (FBOP, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (4, Arg0)) }
    Method (FBCK, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (5, Arg0)) }
    Method (FBHL, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (6, Arg0)) }
    Method (FBGO, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (7, Arg0)) }
    Method (FBCL, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (8, Arg0)) }
    Method (DGEN, 0, NotSerialized) { Return (\_SB.WFI0.DCTL (Zero, Zero)) }
    Method (CTOP, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (10, Arg0)) }
    Method (CTCK, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (11, Arg0)) }
    Method (CTOF, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (12, Arg0)) }
    Method (CTON, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (13, Arg0)) }
    Method (CTDS, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (14, Arg0)) }
    Method (CTCL, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (15, Arg0)) }
    Method (CTQT, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (16, Arg0)) }
    Method (SGCK, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (9, Arg0)) }
    Method (DENT, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (One, Arg0)) }
    Method (DJRD, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (17, Arg0)) }
    Method (DQJR, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (18, Arg0)) }
    Method (DQTR, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (19, Arg0)) }
    Method (DEXT, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (2, Arg0)) }
    Method (DQUX, 1, NotSerialized) { Return (\_SB.WFI0.DCTL (3, Arg0)) }
    Method (_STA, 0, NotSerialized) {
        If ((\_SB.WFI0.WENA == One) && (\_SB.WFI0.FGET (0) == 0x31484357) &&
            (\_SB.WFI0.FGET (4) == 6) && (\_SB.WFI0.FGET (8) == 64) &&
            (\_SB.WFI0.FGET (12) == 2) && (\_SB.WFI0.FGET (16) == 0x447514E4) &&
            (\_SB.WFI0.FGET (24) == 0x02800005) && (\_SB.WFI0.FGET (28) == 0x437514E4) &&
            (\_SB.WFI0.FGET (56) == 0x31484357) && (\_SB.WFI0.FGET (60) == 0)) { Return (0x0F) }
        Return (Zero)
    }
}

        Name (BKPA, 0xB7415B00)
        OperationRegion (BKRG, SystemMemory, BKPA, 4)
        Field (BKRG, DWordAcc, NoLock, Preserve) { BKOK, 32 }
        Method (BKST, 0, NotSerialized)
        {
            If (BKPA == Zero) { Return (Zero) }
            If (BKOK == 0x314F4B42) { Return (0x0F) }
            Return (Zero)
        }

        Device (BGP0)
        {
            Name (_HID, "NNBK0090")
            Name (_UID, Zero)
            Method (_STA, 0, NotSerialized) { Return (\_SB.BKST ()) }
            Name (_CRS, ResourceTemplate ()
            {
                // GPA0 CON, EINT_CON, EINT_MASK, EINT_PEND. Only pins 3 and 4.
                Memory32Fixed (ReadWrite, 0x15850000, 4)
                Memory32Fixed (ReadWrite, 0x15850700, 4)
                Memory32Fixed (ReadWrite, 0x15850900, 4)
                Memory32Fixed (ReadWrite, 0x15850A00, 4)
                // GPA2, same registers. Only pin 4.
                Memory32Fixed (ReadWrite, 0x15850040, 4)
                Memory32Fixed (ReadWrite, 0x15850708, 4)
                Memory32Fixed (ReadWrite, 0x15850908, 4)
                Memory32Fixed (ReadWrite, 0x15850A08, 4)
                // One interrupt per logical bank: power, volume up, volume down.
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) {57}
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) {40}
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) {41}
            })
        }

        Device (BTNS)
        {
            Name (_HID, "ACPI0011")
            Name (_UID, Zero)
            Name (_DEP, Package () { \_SB.BGP0 })
            Method (_STA, 0, NotSerialized) { Return (\_SB.BKST ()) }
            Name (_CRS, ResourceTemplate ()
            {
                // Each virtual pin is pin zero in its own GpioClx bank. 500 x 10 us = 5 ms.
                GpioInt (Edge, ActiveBoth, Exclusive, PullDefault, 500,
                         "\\_SB.BGP0", 0, ResourceConsumer, , ) {0}
                GpioInt (Edge, ActiveBoth, Exclusive, PullDefault, 500,
                         "\\_SB.BGP0", 0, ResourceConsumer, , ) {1}
                GpioInt (Edge, ActiveBoth, Exclusive, PullDefault, 500,
                         "\\_SB.BGP0", 0, ResourceConsumer, , ) {2}
            })
            Name (_DSD, Package ()
            {
                ToUUID ("FA6BD625-9CE8-470D-A2C7-B3CA36C4282E"),
                Package ()
                {
                    // Portable Device Control top-level collection.
                    Package () {0, 1, 0, 0x01, 0x0D},
                    // Control, interrupt index, collection, HID usage page, HID usage.
                    Package () {1, 0, 1, 0x01, 0x81}, // System Power Down
                    Package () {1, 1, 1, 0x0C, 0xE9}, // Volume Increment
                    Package () {1, 2, 1, 0x0C, 0xEA}  // Volume Decrement
                }
            })
        }
        Device (GPI1)
        {
            Name (_HID, "NNTC0091")
            Name (_UID, Zero)
            Name (_STA, 0xD8)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadOnly,  0x15850020, 0x0C)
                Memory32Fixed (ReadOnly,  0x15850704, 0x04)
                Memory32Fixed (ReadWrite, 0x15850904, 0x04)
                Memory32Fixed (ReadWrite, 0x15850A04, 0x04)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 45 }
            })
        }
        Device (TSP0)
        {
            Name (_HID, "NNTC0092")
            Name (_DEP, Package () { \_SB.GPI1 })
            Name (_UID, Zero)
            Name (_STA, 0xDA)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x104B0000, 0x1000)
                Memory32Fixed (ReadOnly, 0x10400000, 0x8000)
                Memory32Fixed (ReadOnly, 0x10421000, 0x1000)
                Memory32Fixed (ReadOnly, 0x10430000, 0x1000)
                Memory32Fixed (ReadOnly, 0x1A240000, 0x3000)
                Memory32Fixed (ReadWrite, 0x8BADF000, 0x1000)
                GpioInt (Level, ActiveLow, Exclusive, PullDefault, 0, "\\_SB.GPI1", 0,
                         ResourceConsumer, , ) { 0 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 420 }
            })
        }
        Device (UFS0)
        {
            Name (_HID, "NNUF0078")
            Name (_UID, Zero)
            Name (_STA, 0xDB)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x13D60000, 0x2000)
                Memory32Fixed (ReadOnly, 0x13C10000, 0x1000)
                Memory32Fixed (ReadWrite, 0x8BADB000, 0x2000)
                Memory32Fixed (ReadWrite, 0x8BADC000, 0x5000)
                Memory32Fixed (ReadWrite, 0x8BAE1000, 0x20000)
                Memory32Fixed (ReadWrite, 0x8BB01000, 0x1000)
                // N976N Samsung DT SPI249 => GIC INTID281. Polling remains
                // unchanged; firmware requires IE0 and a clear, level line.
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 281 }
            })
            // COPYCLK1 UFS0 observation. Exact DWord reads of CPUCL0 and CMU_TOP.
            // No control arguments, calls, sleeps, PLL/divider writes or physical address inputs.
            // Both passes are returned. The driver rejects transitions and unmatched profiles.
            OperationRegion (CPCR, SystemMemory, 0x1D020000, 0x100C)
            Field (CPCR, DWordAcc, NoLock, Preserve)
            {
                Offset (0x0100), CR02, 32,
                Offset (0x0160), CR03, 32,
                Offset (0x1000), CR00, 32,
                Offset (0x1008), CR01, 32
            }

            OperationRegion (CTPR, SystemMemory, 0x1A240000, 0x2084)
            Field (CTPR, DWordAcc, NoLock, Preserve)
            {
                Offset (0x0100), UR15, 32,
                Offset (0x0120), UR16, 32,
                Offset (0x0160), UR07, 32,
                Offset (0x0180), TM00, 32,
                Offset (0x01A0), UR08, 32,
                Offset (0x01C0), TM01, 32,
                Offset (0x01E0), UR09, 32,
                Offset (0x100C), TI00, 32,
                Offset (0x1028), TM02, 32,
                Offset (0x105C), TI01, 32,
                Offset (0x1068), TI02, 32,
                Offset (0x1078), UR04, 32,
                Offset (0x107C), TI03, 32,
                Offset (0x1080), TI04, 32,
                Offset (0x10DC), UR14, 32,
                Offset (0x10E0), UR17, 32,
                Offset (0x1808), TI05, 32,
                Offset (0x1824), TM03, 32,
                Offset (0x1850), TI06, 32,
                Offset (0x1864), UR05, 32,
                Offset (0x1868), TI07, 32,
                Offset (0x186C), TI08, 32,
                Offset (0x18CC), UR10, 32,
                Offset (0x18D4), UR11, 32,
                Offset (0x18E4), UR12, 32,
                Offset (0x18EC), UR13, 32,
                Offset (0x2080), UR06, 32
            }

            // CLKOBS3. Two bounded read-only passes of CMU_TOP configuration.
            Method (CRAW, 0, Serialized)
            {
                Local0 = Buffer (0x98) { 0x43, 0x52, 0x57, 0x33, 0x02, 0x00, 0x00, 0x00 }
                CreateDWordField (Local0, 0x08, W000)
                Store (TM00, W000)
                CreateDWordField (Local0, 0x0C, W001)
                Store (TM01, W001)
                CreateDWordField (Local0, 0x10, W002)
                Store (TM02, W002)
                CreateDWordField (Local0, 0x14, W003)
                Store (TM03, W003)
                CreateDWordField (Local0, 0x18, W004)
                Store (UR04, W004)
                CreateDWordField (Local0, 0x1C, W005)
                Store (UR05, W005)
                CreateDWordField (Local0, 0x20, W006)
                Store (UR06, W006)
                CreateDWordField (Local0, 0x24, W007)
                Store (UR07, W007)
                CreateDWordField (Local0, 0x28, W008)
                Store (UR08, W008)
                CreateDWordField (Local0, 0x2C, W009)
                Store (UR09, W009)
                CreateDWordField (Local0, 0x30, W010)
                Store (UR10, W010)
                CreateDWordField (Local0, 0x34, W011)
                Store (UR11, W011)
                CreateDWordField (Local0, 0x38, W012)
                Store (UR12, W012)
                CreateDWordField (Local0, 0x3C, W013)
                Store (UR13, W013)
                CreateDWordField (Local0, 0x40, W014)
                Store (UR14, W014)
                CreateDWordField (Local0, 0x44, W015)
                Store (UR15, W015)
                CreateDWordField (Local0, 0x48, W016)
                Store (UR16, W016)
                CreateDWordField (Local0, 0x4C, W017)
                Store (UR17, W017)
                CreateDWordField (Local0, 0x50, W018)
                Store (TM00, W018)
                CreateDWordField (Local0, 0x54, W019)
                Store (TM01, W019)
                CreateDWordField (Local0, 0x58, W020)
                Store (TM02, W020)
                CreateDWordField (Local0, 0x5C, W021)
                Store (TM03, W021)
                CreateDWordField (Local0, 0x60, W022)
                Store (UR04, W022)
                CreateDWordField (Local0, 0x64, W023)
                Store (UR05, W023)
                CreateDWordField (Local0, 0x68, W024)
                Store (UR06, W024)
                CreateDWordField (Local0, 0x6C, W025)
                Store (UR07, W025)
                CreateDWordField (Local0, 0x70, W026)
                Store (UR08, W026)
                CreateDWordField (Local0, 0x74, W027)
                Store (UR09, W027)
                CreateDWordField (Local0, 0x78, W028)
                Store (UR10, W028)
                CreateDWordField (Local0, 0x7C, W029)
                Store (UR11, W029)
                CreateDWordField (Local0, 0x80, W030)
                Store (UR12, W030)
                CreateDWordField (Local0, 0x84, W031)
                Store (UR13, W031)
                CreateDWordField (Local0, 0x88, W032)
                Store (UR14, W032)
                CreateDWordField (Local0, 0x8C, W033)
                Store (UR15, W033)
                CreateDWordField (Local0, 0x90, W034)
                Store (UR16, W034)
                CreateDWordField (Local0, 0x94, W035)
                Store (UR17, W035)
                Return (Local0)
            }

            Method (CCLK, 0, Serialized)
            {
                Local0 = Buffer (0x90) { 0x4E, 0x43, 0x4B, 0x31, 0x01, 0x00, 0x00, 0x00 }
                CreateDWordField (Local0, 0x08, V000)
                Store (CR00, V000)
                CreateDWordField (Local0, 0x0C, V001)
                Store (CR01, V001)
                CreateDWordField (Local0, 0x10, V002)
                Store (CR02, V002)
                CreateDWordField (Local0, 0x14, V003)
                Store (CR03, V003)
                CreateDWordField (Local0, 0x18, V004)
                Store (TI00, V004)
                CreateDWordField (Local0, 0x1C, V005)
                Store (TI01, V005)
                CreateDWordField (Local0, 0x20, V006)
                Store (TI02, V006)
                CreateDWordField (Local0, 0x24, V007)
                Store (TI03, V007)
                CreateDWordField (Local0, 0x28, V008)
                Store (TI04, V008)
                CreateDWordField (Local0, 0x2C, V009)
                Store (TI05, V009)
                CreateDWordField (Local0, 0x30, V010)
                Store (TI06, V010)
                CreateDWordField (Local0, 0x34, V011)
                Store (TI07, V011)
                CreateDWordField (Local0, 0x38, V012)
                Store (TI08, V012)
                CreateDWordField (Local0, 0x3C, V013)
                Store (TM00, V013)
                CreateDWordField (Local0, 0x40, V014)
                Store (TM01, V014)
                CreateDWordField (Local0, 0x44, V015)
                Store (TM02, V015)
                CreateDWordField (Local0, 0x48, V016)
                Store (TM03, V016)
                CreateDWordField (Local0, 0x4C, V017)
                Store (CR00, V017)
                CreateDWordField (Local0, 0x50, V018)
                Store (CR01, V018)
                CreateDWordField (Local0, 0x54, V019)
                Store (CR02, V019)
                CreateDWordField (Local0, 0x58, V020)
                Store (CR03, V020)
                CreateDWordField (Local0, 0x5C, V021)
                Store (TI00, V021)
                CreateDWordField (Local0, 0x60, V022)
                Store (TI01, V022)
                CreateDWordField (Local0, 0x64, V023)
                Store (TI02, V023)
                CreateDWordField (Local0, 0x68, V024)
                Store (TI03, V024)
                CreateDWordField (Local0, 0x6C, V025)
                Store (TI04, V025)
                CreateDWordField (Local0, 0x70, V026)
                Store (TI05, V026)
                CreateDWordField (Local0, 0x74, V027)
                Store (TI06, V027)
                CreateDWordField (Local0, 0x78, V028)
                Store (TI07, V028)
                CreateDWordField (Local0, 0x7C, V029)
                Store (TI08, V029)
                CreateDWordField (Local0, 0x80, V030)
                Store (TM00, V030)
                CreateDWordField (Local0, 0x84, V031)
                Store (TM01, V031)
                CreateDWordField (Local0, 0x88, V032)
                Store (TM02, V032)
                CreateDWordField (Local0, 0x8C, V033)
                Store (TM03, V033)
                Return (Local0)
            }
        }
        // LIVE1 HSI45 owner; polling only, GIC114 remains masked. TOP is
        // read-only and explicitly shared by both paired Windows drivers.
        Device (DVF0)
        {
            Name (_HID, "NNDF0090")
            Name (_UID, Zero)
            Name (_STA, 0xD9)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x15900000, 0x1000)
                Memory32Fixed (ReadWrite, 0x02039000, 0x30000)
                Memory32Fixed (ReadWrite, 0x8BAD9000, 0x1000)
            })
            // The A55 PLL uses the same read-only evaluator as .17.
            Method (DPLL, 0, Serialized) { Return (\_SB.UFS0.CCLK ()) }
        }

        Device (G76M) {
            Name (_HID, "N97G0004")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Method (_STA, 0, NotSerialized) { If (\_SB.CPU3._STA == 0x0F) { Return (0x0F) } Return (Zero) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadOnly, 0x15862000, 0x1000)
                Memory32Fixed (ReadOnly, 0x18402000, 0x1000)
                Memory32Fixed (ReadWrite, 0x18500000, 0x1000)
                Memory32Fixed (ReadOnly, 0x1A240000, 0x3000)
                Memory32Fixed (ReadWrite, 0x18502000, 0x1000)
                Memory32Fixed (ReadWrite, 0x18501000, 0x1000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 321 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 319 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 320 }
            })
        }

        Device (BAT0)
        {
            Name (_HID, "NNBT0089")
            Name (_UID, Zero)
            Name (_STA, 0xDF)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x15D60000, 0x1000)
                Memory32Fixed (ReadWrite, 0x15C22030, 0x4)
                Memory32Fixed (ReadWrite, 0x15C0304C, 0x4)
                Memory32Fixed (ReadWrite, 0x15C30180, 0x10)
                Memory32Fixed (ReadWrite, 0x15C301A0, 0x10)
                Memory32Fixed (ReadOnly, 0x15C00100, 0x4)
                Memory32Fixed (ReadOnly, 0x15C01020, 0x4)
                Memory32Fixed (ReadOnly, 0x15C01824, 0x4)
                Memory32Fixed (ReadOnly, 0x15800100, 0x44)
                Memory32Fixed (ReadOnly, 0x15801004, 0x4)
                Memory32Fixed (ReadOnly, 0x15801804, 0x4)
                Memory32Fixed (ReadOnly, 0x1580200C, 0x4)
                Memory32Fixed (ReadOnly, 0x15C02010, 0x4)
                Memory32Fixed (ReadOnly, 0x15C0206C, 0x4)
                Memory32Fixed (ReadOnly, 0x15C0205C, 0x4)
                Memory32Fixed (ReadOnly, 0x15C02088, 0x4)
                Memory32Fixed (ReadOnly, 0x15C0208C, 0x4)
                Memory32Fixed (ReadOnly, 0x1A240000, 0x3000)
                Memory32Fixed (ReadWrite, 0x15C40000, 0x100)
                Memory32Fixed (ReadOnly, 0x15C01000, 0x4)
                Memory32Fixed (ReadOnly, 0x15C01800, 0x4)
                Memory32Fixed (ReadOnly, 0x15C01804, 0x4)
                Memory32Fixed (ReadOnly, 0x15C02004, 0x4)
                Memory32Fixed (ReadOnly, 0x15C02008, 0x4)
                Memory32Fixed (ReadOnly, 0x15C03000, 0x4)
                Memory32Fixed (ReadOnly, 0x15C03008, 0x4)
                Memory32Fixed (ReadOnly, 0x15C0300C, 0x4)
                Memory32Fixed (ReadWrite, 0x8BADE000, 0x1000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) {116}
            })
        }
    }
}
