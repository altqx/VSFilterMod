#include <math.h>

/* Avoid glibc 2.35's versioned hypotf@GLIBC_2.35 (pulled in by HarfBuzz on
 * Ubuntu 22.04) so Linux builds stay within the glibc 2.34 floor. Squaring
 * any finite float in double cannot overflow or underflow. */
__attribute__((visibility("hidden")))
float __wrap_hypotf(float x, float y)
{
    if (isinf(x) || isinf(y))
        return INFINITY;
    double dx = (double)x;
    double dy = (double)y;
    return (float)sqrt(dx * dx + dy * dy);
}
