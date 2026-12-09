        Device (M4OB)
        {
            Name (_HID, EisaId ("PNP0C14"))
            Name (_UID, 0x6401)
            Method (_STA, 0, NotSerialized) { Return (\_SB.CPU3._STA) }
            Name (_WDG, Buffer () { GUID_BLOCKS })
            Method (WQBM, 1, NotSerialized) { Return (Buffer () { BINARY_MOF }) }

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
