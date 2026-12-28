// A function as a value starts a thread, a compound literal is a list and what LispBM gives is indexed as a list
int count = 0;

void counter(void) {
    for (int i = 0; i < 3; i++) {
        count += 2;
        sleep(0.01);
    }
}

void main(void) {
    spawn(150, counter);
    sleep(0.2);
    printf("%d\n", count);
    lbm_value l = append((int[]){1, 2}, (lbm_value){3, count});
    printf("%d %d %d\n", l[0], l[3], length(l));
    lbm_value nothing = nil;
    if (nothing == NULL) print("nil");
    // What a function of LispBM gave can be compared with NULL when it was declared as a number too
    int found = ix(l, 10);
    if (found == NULL) found = -1;
    printf("%d\n", found);
    print(rest((uint8_t[]){7, 8, 9})[1]);
}
