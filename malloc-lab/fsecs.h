/*
 * 한글 안내 주석
 * - 초 단위 측정 함수 선언 파일입니다.
 */

typedef void (*fsecs_test_funct)(void *);

void init_fsecs(void);
double fsecs(fsecs_test_funct f, void *argp);
