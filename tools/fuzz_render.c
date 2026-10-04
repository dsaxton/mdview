/* Optional libFuzzer harness; not part of the executable or source build. */
#include "mdview.h"
#include <stdint.h>
#include <stdlib.h>

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    (void)argc;
    (void)argv;
    if (!freopen("/dev/null", "w", stdout)) abort();
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    Output output = {stdout, 0, 0};
    RenderOptions options;
    options.output = &output;
    options.width = size ? 1 + data[0] % 120 : 80;
    options.color = size ? data[0] & 1 : 0;
    if (size) (void)render_markdown((const char *)data + 1, size - 1,
                                    &options);
    return 0;
}
