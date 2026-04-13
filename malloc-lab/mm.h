/*
 * 한글 안내 주석
 * - malloc 패키지 인터페이스와 팀 정보 구조체 선언 파일입니다.
 */

#include <stdio.h>

extern int mm_init(void);
extern void *mm_malloc(size_t size);
extern void mm_free(void *ptr);
extern void *mm_realloc(void *ptr, size_t size);

/*
 * 학생은 1~2인 팀으로 진행하며,
 * 아래 구조체에 팀 이름/이름/ID 정보를 채워 넣습니다.
 */
typedef struct {
    char *teamname; /* 팀 이름(ID1+ID2 또는 ID1) */
    char *name1;    /* 첫 번째 팀원 이름 */
    char *id1;      /* 첫 번째 팀원 로그인 ID */
    char *name2;    /* 두 번째 팀원 이름(없으면 빈 문자열) */
    char *id2;      /* 두 번째 팀원 로그인 ID(없으면 빈 문자열) */
} team_t;

extern team_t team;