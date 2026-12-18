/* SPDX-License-Identifier: MIT
 * SEC78 FIX1: bounded observation only, including the accepted-EBS callback.
 * No Boot Services, GOP, allocation, register access or counter-property query.
 */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <N976nEbsCheckpoint.h>
#include <N976nSec78DiagnosticMode.h>
#include <N976nWindowsBoot.h>

volatile N976N_EBS_CHECKPOINT_REPORT mN976nEbsCheckpointReport;
STATIC BOOLEAN mPrepared, mBusy, mClosed;

STATIC VOID Invalid (UINT64 Why) {
  if (mN976nEbsCheckpointReport.InvalidCalls != MAX_UINT64) {
    ++mN976nEbsCheckpointReport.InvalidCalls;
  }
  mN976nEbsCheckpointReport.LastInvalid = Why;
}

VOID N976nEbsCheckpointPrepare (UINT64 Frequency) {
  if (mClosed) { return; }
  if (mPrepared || mBusy) { Invalid (N976N_EBS_INVALID_PREPARE); return; }
  mPrepared = TRUE;
  mN976nEbsCheckpointReport.Frequency = Frequency;
  mN976nEbsCheckpointReport.Mode = N976nSec78DiagnosticMode;
  MemoryFence ();
}

VOID N976nEbsCheckpoint (UINT64 Mark, BOOLEAN Hold) {
  UINT64 Bit;
  (VOID)Hold;  /* Retained ABI. QUIET1 never pauses a live OS handoff for a photograph. */
  if (mClosed) { return; }
  if (mBusy) { Invalid (N976N_EBS_INVALID_REENTRY); return; }
  if ((Mark < 1 || Mark > 6) && Mark != 0xE0) {
    Invalid (N976N_EBS_INVALID_MARK); return;
  }
  mBusy = TRUE;
  /* A missing Prepare leaves frequency0 (no wait); a late Prepare cannot reset
   * the already observed state. The build identity is still visible. */
  mPrepared = TRUE;
  mN976nEbsCheckpointReport.Mode = N976nSec78DiagnosticMode;
  Bit = Mark == 0xE0 ? (1ULL << 63) : (1ULL << (Mark - 1));
  mN976nEbsCheckpointReport.Mark = Mark;
  if (mN976nEbsCheckpointReport.Count != MAX_UINT64) {
    ++mN976nEbsCheckpointReport.Count;
  }
  mN976nEbsCheckpointReport.Seen |= Bit;
  mN976nEbsCheckpointReport.PauseExit = N976N_EBS_PAUSE_NONE;
  mN976nEbsCheckpointReport.Start = 0;
  mN976nEbsCheckpointReport.Last = 0;
  mN976nEbsCheckpointReport.Elapsed = 0;
  mN976nEbsCheckpointReport.Loops = 0;
  mN976nEbsCheckpointReport.SameClock = 0;
  /* Keep retry/accepted-EBS markers in RAM. Windows owns the full framebuffer. */
  if (Mark == 6) { mClosed = TRUE; mN976nEbsCheckpointReport.Closed = 1; }
  MemoryFence ();
  mBusy = FALSE;
}
