#include "functions.h"

#include <float.h>
#include <math.h>

float E(int x) {
    if (x <= 0) return NAN;

    double sum = 1.0;
    double term = 1.0;

    for (int n = 1; n <= x; n++) {
        term /= n;

        if (sum + term == sum) {break;}

        sum += term;
    }

    return (float)sum;
}

float Square(float A, float B) {
    if (!isfinite(A) || !isfinite(B) || A <= 0 || B <= 0) {
        return NAN;
    }

    double result = (double)A * B / 2.0;

    if (result > FLT_MAX) return NAN;

    return (float)result;
}
