#define RM_ROLE 2U
#ifndef N976N_RESET_MARK_JOURNAL_H
#define N976N_RESET_MARK_JOURNAL_H

/* RM_ROLE is supplied by the per-image overlay. Every persisted cache line
   authenticates its own slot, role and trial token against the other lines. */
#define RM_PAGE_BASE 0x94000000ULL
#define RM_SPAN      0x10000ULL
#define RM_ENTRY     1U
#define RM_PRE_PMU   2U
#define RM_ARMED     0U
#define RM_LOST      3U
#define RM_TORN      4U
#define RM_NO_TYPE   0xffffffffU
#define RM_HOB_GUID  {0x9cf5132b,0x59fd,0x4308,{0x97,0x54,0x16,0x24,0x11,0x50,0x98,0x72}}
#define RM_SIGNATURE 0x4e393736524d3100ULL

typedef struct { UINT64 V[8]; } RM_LINE;
typedef struct { RM_LINE Header, Entry, Pre, Tail; } RM_JOURNAL;
typedef struct { UINT64 Nonce; UINT32 Role, State, ResetType, Version, FinalType, Reserved; } RM_RESULT;

static inline UINT64 RmTag (UINT32 Slot) { return RM_SIGNATURE | Slot; }

static inline void RmLineWrite (volatile RM_LINE *L, UINT32 Slot, UINT64 Nonce,
                                UINT32 Role, UINT32 Value) {
  UINT64 Tag = RmTag(Slot), Data = ((UINT64)Role << 32) | Value;
  L->V[0] = 0;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  L->V[1] = ~Tag;
  L->V[2] = Nonce; L->V[3] = ~Nonce;
  L->V[4] = Data; L->V[5] = ~Data;
  L->V[6] = Tag ^ Nonce ^ Data; L->V[7] = ~L->V[6];
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  L->V[0] = Tag;
}

static inline BOOLEAN RmLineValid (const volatile RM_LINE *L, UINT32 Slot,
                                    UINT64 Nonce, UINT32 Role, UINT32 Value) {
  UINT64 Tag = RmTag(Slot), Data = ((UINT64)Role << 32) | Value;
  return Nonce && (Role == 1 || Role == 2) && L->V[0] == Tag &&
    L->V[1] == ~Tag && L->V[2] == Nonce && L->V[3] == ~Nonce &&
    L->V[4] == Data && L->V[5] == ~Data &&
    L->V[6] == (Tag ^ Nonce ^ Data) && L->V[7] == ~(Tag ^ Nonce ^ Data);
}

static inline RM_RESULT RmRead (const volatile RM_JOURNAL *J) {
  RM_RESULT R = {0, 0, RM_LOST, RM_NO_TYPE, 1, RM_NO_TYPE, 0};
  UINT64 Nonce = J->Header.V[2];
  UINT32 Role = (UINT32)(J->Header.V[4] >> 32);
  if (!RmLineValid(&J->Header, 1, Nonce, Role, 0)) return R;
  R.Nonce = Nonce; R.Role = Role; R.State = RM_TORN;
  if (!RmLineValid(&J->Tail, 6, Nonce, Role, 0)) return R;
  BOOLEAN NoPre = RmLineValid(&J->Pre, 3, Nonce, Role, RM_NO_TYPE);
  if (RmLineValid(&J->Entry, 2, Nonce, Role, RM_NO_TYPE)) {
    if (NoPre) R.State = RM_ARMED;
    return R;
  }
  UINT32 Type = (UINT32)J->Entry.V[4];
  if (!RmLineValid(&J->Entry, 4, Nonce, Role, Type)) return R;
  R.ResetType = Type;
  if (NoPre) R.State = RM_ENTRY;
  else {
    UINT32 Final = (UINT32)J->Pre.V[4];
    if ((Final == 0 || Final == 1 || Final == 3) &&
        RmLineValid(&J->Pre, 5, Nonce, Role, Final)) {
      R.State = RM_PRE_PMU; R.FinalType = Final;
    }
  }
  return R;
}

static inline void RmArm (volatile RM_JOURNAL *J, UINT64 Nonce) {
  J->Header.V[0] = 0;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  RmLineWrite(&J->Entry, 2, Nonce, RM_ROLE, RM_NO_TYPE);
  RmLineWrite(&J->Pre, 3, Nonce, RM_ROLE, RM_NO_TYPE);
  RmLineWrite(&J->Tail, 6, Nonce, RM_ROLE, 0);
  RmLineWrite(&J->Header, 1, Nonce, RM_ROLE, 0);
}

/* The caller serializes writers and cleans the full record to PoC before
   relying on a transition. Entry and final types are independent across fallback requests. */
static inline BOOLEAN RmCommit (volatile RM_JOURNAL *J, UINT32 Stage, UINT32 Type) {
  RM_RESULT R = RmRead(J);
  if (R.Role != RM_ROLE) return FALSE;
  if (Stage == RM_ENTRY && R.State == RM_ARMED)
    RmLineWrite(&J->Entry, 4, R.Nonce, R.Role, Type);
  else if (Stage == RM_PRE_PMU && R.State == RM_ENTRY &&
           (Type == 0 || Type == 1 || Type == 3))
    RmLineWrite(&J->Pre, 5, R.Nonce, R.Role, Type);
  else return FALSE;
  return TRUE;
}
#endif
