// a minus b the shortest way around, so -180 to 180. angle_diff(350.0, 10.0) gives -20.0
float angle_diff(float a, float b) {
    float d = a - b;
    while (d < -180.0) d += 360.0;
    while (d > 180.0) d -= 360.0;
    return d;
}

// norm_angle(-30.0) gives 330.0
float norm_angle(float a) {
    while (a < 0.0) a += 360.0;
    while (a >= 360.0) a -= 360.0;
    return a;
}
