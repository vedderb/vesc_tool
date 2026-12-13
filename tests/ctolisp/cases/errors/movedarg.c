int f(const unsigned char *p) { return p[0]; }
int g(const unsigned char *p) { p++; return f(p); }
