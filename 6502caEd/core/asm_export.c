#include "asm_export.h"

bool asm_image_write_binary(FILE *stream, const asm_image_t *image,
                            uint32_t start, uint32_t end) {
  static const uint8_t zero[ASM_BANK_SIZE] = {0};
  if (!stream || !image || start > end || end > 0xffffffu)
    return false;

  for (uint32_t address = start; address <= end;) {
    const asm_bank_t *bank = image->banks[address >> 16];
    unsigned offset = address & 0xffffu;
    size_t count = ASM_BANK_SIZE - offset;
    uint32_t remaining = end - address + 1u;
    if (count > remaining)
      count = remaining;
    /* The assembler zero-initializes banks before any bytes are written. */
    const uint8_t *data = bank ? bank->data : zero;
    if (fwrite(data + offset, 1, count, stream) != count)
      return false;
    address += (uint32_t)count;
  }
  return !ferror(stream);
}
