// Removes one value that is far off. middle_of_3(5.0, 1.0, 3.0) gives 3.0
float middle_of_3(float a, float b, float c) {
    if (a <= b) {
        return b <= c ? b : (a <= c ? c : a);
    }
    return a <= c ? a : (b <= c ? c : b);
}
