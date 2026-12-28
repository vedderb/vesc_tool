// Never past the goal. step_towards(0.95, 1.0, 0.1) gives 1.0 and step_towards(1.0, 0.0, 0.3) gives 0.7
float step_towards(float value, float goal, float step) {
    if (value < goal) {
        return value + step < goal ? value + step : goal;
    }
    return value - step > goal ? value - step : goal;
}
