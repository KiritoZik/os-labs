#include "functions.h"

#include <float.h>
#include <math.h>

float E(int x) {
    if (x <= 0) {return NAN;}

    return (float)pow(1.0 + 1.0 / x, x);
}

float Square(float A, float B) {
    if (!isfinite(A) || !isfinite(B) || A <= 0 || B <= 0) {
        return NAN;
    }

    double result = (double)A * B;

    if (result > FLT_MAX) {return NAN;}

    return (float)result;
}
