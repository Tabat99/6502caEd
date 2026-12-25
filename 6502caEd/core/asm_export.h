#pragma once

#include <stdio.h>
#include "asm.h"

/* Write the inclusive physical address range as a raw, headerless binary.
 * File offset 0 corresponds to start. Unwritten bytes are zero-filled.
 * Works directly from the sparse image without assembling a flat 16 MiB buffer.
 * The caller opens the stream in binary mode, checks flush/close and owns it.
 * Returns false for invalid arguments or an incomplete write. */
bool asm_image_write_binary(FILE *stream, const asm_image_t *image,
                            uint32_t start, uint32_t end);
