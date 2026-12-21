#pragma once

// The shared Stream stand-in. This suite keeps its own include directory so the
// real rweather SHA256/AES headers win over test/mocks' non-cryptographic ones.
#include "../../mocks/Stream.h"
