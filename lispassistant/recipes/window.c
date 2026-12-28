#define NUM 7 // How many of the last samples are kept
float window[NUM];
int count = 0; // How many samples there are so far, up to NUM
int pos = 0;   // Where the next sample goes, around and around

void add_sample(float x) {
    window[pos] = x;
    pos = (pos + 1) % NUM;
    if (count < NUM) count++;
}

float average(void) {
    float sum = 0.0;
    for (int i = 0; i < count; i++) sum += window[i];
    return sum / count;
}

// The middle one when they are sorted, for which a sorted copy is made
float median(void) {
    float sorted[NUM];
    for (int i = 0; i < count; i++) {
        float x = window[i];
        int j = i;
        while (j > 0 && sorted[j - 1] > x) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = x;
    }
    return sorted[count / 2];
}

// Takes 10 samples per second in a thread of its own, so 7 are from the last 0.7 seconds
void sample_loop(void) {
    while (1) {
        add_sample(get_temp_fet());
        sleep(0.1);
    }
}

void main(void) {
    spawn(150, sample_loop); // Starts the function as a thread with a stack of 150
    sleep(0.3); // Until there are some samples
    while (1) { // Uses the result more slowly
        printf("%f %f\n", average(), median());
        sleep(1.0);
    }
}
