/* SPDX-License-Identifier: BSD-2-Clause-Patent
   The public GOP stays native. Only the private HII text bitmap is enlarged. */
STATIC UINTN
N976nFontScale (UINTN Width, UINTN Height)
{
  return (Width == 1440 && Height == 3040) ? 2 : 1;
}

typedef struct {
  EFI_GRAPHICS_OUTPUT_PROTOCOL       Output;
  EFI_GRAPHICS_OUTPUT_PROTOCOL       *Physical;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL      *Pixels;
  UINTN                              X, Y, MaxWidth;
} N976N_TEXT_ROW;

/* StringToImage emits the pixels of one shaped row, already colored, as
   a contiguous EfiBltBufferToVideo. Limit this private sink to that contract. */
STATIC EFI_STATUS EFIAPI
N976nBltTextRow (
  EFI_GRAPHICS_OUTPUT_PROTOCOL *This, EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Buffer,
  EFI_GRAPHICS_OUTPUT_BLT_OPERATION Op, UINTN Sx, UINTN Sy, UINTN Dx,
  UINTN Dy, UINTN Width, UINTN Height, UINTN Delta
  )
{
  N976N_TEXT_ROW *Row = (N976N_TEXT_ROW *)This;
  if (Op != EfiBltBufferToVideo || Buffer == NULL || Row->Pixels == NULL ||
      Sx != 0 || Sy != 0 || Dx != 0 || Dy != 0 || Delta != 0 ||
      Width == 0 || Width > Row->MaxWidth || Row->MaxWidth > 720 ||
      Height == 0 || Height > EFI_GLYPH_HEIGHT) {
    return EFI_INVALID_PARAMETER;
  }
  UINTN Pitch = Width * 2;
  for (UINTN Y = 0; Y < Height; ++Y) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Dst = &Row->Pixels[2 * Y * Pitch];
    for (UINTN X = 0; X < Width; ++X) {
      Dst[2 * X] = Dst[2 * X + 1] = Buffer[Y * Width + X];
    }
    CopyMem (Dst + Pitch, Dst, Pitch * sizeof (*Dst));
  }
  return Row->Physical->Blt (Row->Physical, Row->Pixels, EfiBltBufferToVideo,
                             0, 0, Row->X, Row->Y, Pitch, 2 * Height,
                             Pitch * sizeof (*Row->Pixels));
}

/* Preserve the exact underlying pixels when the cursor toggles, including
   background/graphics that did not originate in the scaled text renderer. */
STATIC EFI_STATUS
N976nScaledCursor (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN X, UINTN Y,
                   UINT32 Foreground, CONST EFI_NARROW_GLYPH *Cursor)
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL_UNION Pixels[2 * EFI_GLYPH_HEIGHT][2 * EFI_GLYPH_WIDTH];
  EFI_STATUS Status = Gop->Blt (Gop, (VOID *)Pixels, EfiBltVideoToBltBuffer,
                                X, Y, 0, 0, 2 * EFI_GLYPH_WIDTH, 2 * EFI_GLYPH_HEIGHT,
                                sizeof (Pixels[0]));
  if (EFI_ERROR (Status)) return Status;
  for (UINTN Row = 0; Row < 2 * EFI_GLYPH_HEIGHT; ++Row) {
    for (UINTN Col = 0; Col < 2 * EFI_GLYPH_WIDTH; ++Col) {
      if (Cursor->GlyphCol1[Row / 2] & (0x80U >> (Col / 2))) {
        Pixels[Row][Col].Raw ^= Foreground;
      }
    }
  }
  return Gop->Blt (Gop, (VOID *)Pixels, EfiBltBufferToVideo,
                   0, 0, X, Y, 2 * EFI_GLYPH_WIDTH, 2 * EFI_GLYPH_HEIGHT, sizeof (Pixels[0]));
}
