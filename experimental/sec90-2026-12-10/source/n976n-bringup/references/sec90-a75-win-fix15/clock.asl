        Device (AC16)
        {
            Name (_HID, EisaId ("PNP0C14"))
            Name (_UID, 0x416)
            Method (_STA, 0, NotSerialized) { Return (\_SB.CPU3._STA) }
            Name (_WDG, Buffer () { GUID_BLOCKS })
            Method (WQBM, 1, NotSerialized) { Return (Buffer () { BINARY_MOF }) }

            Name (MKPA, 0x714A0416)
            Name (MKPB, 0x714A0516)
            OperationRegion (OSAA, SystemMemory, MKPA, 4)
            Field (OSAA, DWordAcc, NoLock, Preserve) { OS04, 32 }
            OperationRegion (OSAB, SystemMemory, MKPB, 4)
            Field (OSAB, DWordAcc, NoLock, Preserve) { OS05, 32 }
            OperationRegion (MREG, SystemMemory, 0x1D031000, 4)
            Field (MREG, DWordAcc, NoLock, Preserve) { CMUX, 32 }
            OperationRegion (PREG, SystemMemory, 0x1D030120, 4)
            Field (PREG, DWordAcc, NoLock, Preserve) { CPLL, 32 }
            OperationRegion (DREG, SystemMemory, 0x1D031804, 4)
            Field (DREG, DWordAcc, NoLock, Preserve) { CDIV, 32 }

            Method (WQCK, 1, Serialized)
            {
                Local0 = Buffer (36) {}
                If ((Arg0 != Zero) || (\_SB.CPU3._STA != 15) ||
                    (MKPA == Zero) || (MKPB == Zero)) { Return (Local0) }
                CreateDWordField (Local0, 0, SV16)
                CreateDWordField (Local0, 4, SJ04)
                CreateDWordField (Local0, 8, SJ05)
                CreateDWordField (Local0, 12, SMX0)
                CreateDWordField (Local0, 16, SPL0)
                CreateDWordField (Local0, 20, SDV0)
                CreateDWordField (Local0, 24, SMX1)
                CreateDWordField (Local0, 28, SPL1)
                CreateDWordField (Local0, 32, SDV1)
                SV16 = One
                SJ04 = OS04
                SJ05 = OS05
                If ((SJ04 == 0x574A) && (SJ05 == 0x574A))
                {
                    SMX0 = CMUX
                    SPL0 = CPLL
                    SDV0 = CDIV
                    SMX1 = CMUX
                    SPL1 = CPLL
                    SDV1 = CDIV
                }
                Return (Local0)
            }
        }
