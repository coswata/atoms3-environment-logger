#pragma once
#include <readings.hpp>

namespace sensors {
void run(void *);
readings::Sample latest();
}
