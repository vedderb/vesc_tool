// The names of LispBM: a name in capitals is a symbol, a function that is not declared is one of LispBM and an
// lbm_value is any value
lbm_value modes[] = {MODE_ECO, MODE_SPORT};
lbm_value limits[] = {10, 20, 30};
lbm_value mode = MODE_ECO;
char *labels[] = {"eco", "sport"};
int n = 0;

// How many are in a list
int count(lbm_value lst) {
    return length(lst);
}

void main(void) {
    print(mode);
    mode = modes[1];
    if (mode == MODE_SPORT) {
        print("sport"); // Symbols are compared with eq
    }
    if (mode != MODE_ECO) print("not eco");
    limits[1] = 25;
    for (int i = 0; i < count(limits); i++) {
        n += limits[i];
    }
    printf("%d %d\n", n, count(labels));
    print(THICKNESS(3));
    print(FILLED);
    print(ROUNDED(n));
    print(str_merge(labels[0], "-", labels[1]));
    lbm_value sym = 'mode-eco;
    if (sym == 'mode-eco' && !eq(mode, sym)) print("both");
    print(to_float(n) / 2);
    char txt[16];
    sprintf(txt, "%.1f A", first(limits) * 0.5);
    print(txt);
    // A value of LispBM becomes what the format takes
    printf("%d %.1f\n", first(limits) * 0.5, first(limits));
}
