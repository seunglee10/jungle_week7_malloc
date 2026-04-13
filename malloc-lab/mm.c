/*
 * mm.c
 * - implicit free list 기반 동적 메모리 할당기
 * - 학습용: 실행 흐름을 한 줄씩 따라갈 수 있도록 상세 한글 주석 적용
 */

#include <stdio.h>  /* 표준 입출력 */
#include <stdlib.h> /* 표준 라이브러리 */
#include <assert.h> /* assert */
#include <unistd.h> /* 유닉스 API */
#include <string.h> /* memcpy */

#include "mm.h"     /* 과제 인터페이스 선언 */
#include "memlib.h" /* 가상 힙(mem_sbrk 등) */

/* ===== 기본 크기 상수 ===== */
#define WSIZE 4             /* 헤더/푸터 1워드 = 4바이트 */
#define DSIZE 8             /* 더블워드 = 8바이트(정렬 기준) */
#define CHUNKSIZE (1 << 12) /* 힙 기본 확장량 = 4096바이트 */

/* ===== 유틸 매크로 ===== */
#define MAX(x, y) ((x) > (y) ? (x) : (y))

/* ===== 헤더/푸터 조작 ===== */
#define PACK(size, alloc) ((size) | (alloc))       /* (크기 | 할당비트)로 1워드 생성 */
#define GET(p) (*(unsigned int *)(p))              /* p 위치 워드 읽기 */
#define PUT(p, val) (*(unsigned int *)(p) = (val)) /* p 위치 워드 쓰기 */
#define GET_SIZE(p) (GET(p) & ~0x7)                /* 하위 3비트 제거 => 블록 크기 */
#define GET_ALLOC(p) (GET(p) & 0x1)                /* 최하위 1비트 => 할당 여부 */

/* ===== 블록 포인터(bp) 기준 주소 계산 ===== */
#define HDRP(bp) ((char *)(bp) - WSIZE)                                 /* payload -> header */
#define FTRP(bp) ((char *)(bp) + GET_SIZE(HDRP(bp)) - DSIZE)            /* payload -> footer */
#define NEXT_BLKP(bp) ((char *)(bp) + GET_SIZE(((char *)(bp) - WSIZE))) /* 다음 블록 payload */
#define PREV_BLKP(bp) ((char *)(bp) - GET_SIZE(((char *)(bp) - DSIZE))) /* 이전 블록 payload */

/* ===== 정렬 ===== */
#define ALIGNMENT 8                                     /* 8바이트 정렬 */
#define ALIGN(size) (((size) + (ALIGNMENT - 1)) & ~0x7) /* size를 8의 배수로 올림 */
#define SIZE_T_SIZE (ALIGN(sizeof(size_t)))             /* size_t 정렬 단위(현재 직접 사용은 적음) */

/* 힙 순회 시작 기준 포인터(프롤로그 payload 위치) */
static char *heap_listp;

/* 내부 헬퍼 함수 원형 */
static void *extend_heap(size_t words);    /* 힙 확장 */
static void *coalesce(void *bp);           /* 인접 free 병합 */
static void *find_fit(size_t asize);       /* first-fit 탐색 */
static void place(void *bp, size_t asize); /* 블록 배치/분할 */

/*********************************************************
 * NOTE TO STUDENTS: Before you do anything else, please
 * provide your team information in the following struct.
 ********************************************************/
team_t team = {
    /* Team name */
    "ateam",
    /* First member's full name */
    "Harry Bovik",
    /* First member's email address */
    "bovik@cs.cmu.edu",
    /* Second member's full name (leave blank if none) */
    "",
    /* Second member's email address (leave blank if none) */
    ""};

/*
 * mm_init
 * - 힙 기본 구조를 만들고 초기 free 블록을 확장한다.
 */
int mm_init(void)
{
    /* memlib 내부 힙 상태를 초기화한다. */
    mem_init();

    /*
     * 4워드(16바이트) 확보:
     * [정렬패딩][프롤로그헤더][프롤로그푸터][에필로그헤더]
     */
    if ((heap_listp = mem_sbrk(4 * WSIZE)) == (void *)-1)
    {
        /* 초기 힙 공간 확보 실패 */
        return -1;
    }

    /*
    PUT은 메모리에 값 쓰는 매크로
    PACK은 (블록 크기 + 할당비트)를 1개 정수로 합치는 매크로
    PACK(8, 1) => “크기 8, 할당됨”을 한 워드 값으로 만든 것
    PUT(addr, PACK(8,1)) => 그 값을 addr(헤더/푸터 위치)에 기록
    */

    /* 정렬 패딩(0) 기록 */
    PUT(heap_listp, 0);
    /* 프롤로그 헤더: 크기 8, 할당 상태 */
    PUT(heap_listp + (1 * WSIZE), PACK(DSIZE, 1));
    /* 프롤로그 푸터: 크기 8, 할당 상태 */
    PUT(heap_listp + (2 * WSIZE), PACK(DSIZE, 1));
    /* 에필로그 헤더: 크기 0, 할당 상태 */
    PUT(heap_listp + (3 * WSIZE), PACK(0, 1));

    /* 순회 시작 기준을 프롤로그 payload 쪽으로 이동 */
    heap_listp += (2 * WSIZE);

    /* 초기 가용 블록을 CHUNKSIZE만큼 생성 */
    if (extend_heap(CHUNKSIZE / WSIZE) == NULL)
    {
        /* 확장 실패 시 초기화 실패 */
        return -1;
    }

    /* 초기화 성공 */
    return 0;
}

/*
 * mm_malloc
 * - 요청 크기에 맞는 블록을 찾아 할당한다.
 void *mm_malloc(size_t size)
 => size 바이트를 요청받아 payload 주소(void *)를 반환.
 */
void *mm_malloc(size_t size)
{
    /* 정렬/오버헤더 반영 후 실제 할당 크기 */
    size_t asize;
    /* fit 실패 시 추가 확장 크기 */
    size_t extendsize;
    /* 탐색 대상 블록 포인터 */
    char *bp;

    /* 0바이트 요청은 유효한 할당으로 취급하지 않는다. */
    if (size == 0)
    {
        return NULL;
    }

    /* 최소 블록 크기(16바이트) 보장
    더블워드 DSIZE = 8이라고 선언해뒀음
    */
    if (size <= DSIZE)
    {
        /* 매우 작은 요청은 16바이트 블록으로 처리
        왜냐하면 아주 작은 요청도 블록 구조(헤더/푸터 + 정렬) 때문에 최소 16바이트 필요하니까*/
        asize = 2 * DSIZE;
    }
    else
    {
        /* 요청 + 오버헤드를 8바이트 배수로 올린다. */
        asize = DSIZE * ((size + DSIZE + (DSIZE - 1)) / DSIZE);
    }

    /* 기존 free 블록에서 first-fit 탐색
    asize 들어갈 수 있는 free 블록을 찾아서 주소를 bp에 넣음
    찾았으면(NULL 아님) 아래 실행 */
    if ((bp = find_fit(asize)) != NULL)
    {
        /* 찾은 블록에 실제 배치
        그 블록을 실제 할당 상태로 바꿈(필요하면 분할)*/
        place(bp, asize);
        /* payload 포인터 반환
        사용자에게 payload 주소 반환*/
        return bp;
    }

    /* 적합 블록이 없으면 힙을 늘린다. */
    extendsize = MAX(asize, CHUNKSIZE);

    /* 힙 확장 시도(워드 단위로 전달) */
    if ((bp = extend_heap(extendsize / WSIZE)) == NULL)
    {
        /* 힙 확장 실패 */
        return NULL;
    }

    /* 확장으로 생긴 블록에 배치 */
    place(bp, asize);
    /* payload 포인터 반환 */
    return bp;
}

/*
 * mm_free
 * - 블록을 free 처리하고 인접 블록과 병합한다.
 */
void mm_free(void *bp)
{
    /* 현재 블록 크기 보관용 */
    size_t size;

    /* free(NULL)은 아무 동작 없이 종료 
    bp == NULL 의미:
    bp가 “유효한 주소를 가리키지 않는다(빈 포인터)”는 뜻. 즉 해제할 대상이 없다는 말*/
    if (bp == NULL)
    {
        return;
    }

    /* 헤더에서 현재 블록 사이즈 읽기 
        bp의 헤더 주소를 구해서 그 헤더에 저장된 블록 크기를 읽음
    */
    size = GET_SIZE(HDRP(bp));
    /* 헤더를 free 상태로 변경 
    헤더를 "같은 크기 + 할당비트 0으로 갱신해서 프리 블록으로 만듦"
    */
    PUT(HDRP(bp), PACK(size, 0));
    /* 푸터도 "같은 크기 + 할당비트 0으로 갱신해서 free 상태로 변경 */
    PUT(FTRP(bp), PACK(size, 0));
    /* 단편화를 줄이기 위해서 바로 옆 블록이 free면 합쳐서(병합) 더 큰 free 블록으로 만듦.*/
    coalesce(bp);
}

/*
 * mm_realloc
 * - 새 블록 할당 후 복사/해제 방식으로 재할당한다.
 * 기존 블록을 직접 늘이거나 줄이려고 하지 않고,
새 블록을 하나 만든 뒤, 데이터를 복사하고, 기존 블록을 free한다.
 */

 /*
 realloc(ptr, size)는 의미가:

이미 ptr이 가리키는 메모리가 있는데
그걸 새 크기 size로 다시 맞추고 싶다

예를 들어:

p = malloc(10);
p = realloc(p, 20);

이건

원래 10바이트짜리 블록이 있었고
이제 20바이트짜리로 바꾸고 싶다는 뜻
 */
void *mm_realloc(void *ptr, size_t size)
{
    /* 새로 할당한 블록의 주소를 저장할 포인터 */
    void *newptr;
    /* 기존 블록에서 새 블록으로 몇 바이트 복사할지 저장하는 값 */
    size_t copySize;

    /* 기존 포인터가 없으면 realloc은 malloc처럼 동작 
    기존 블록이 없다”는 건 사실상 “새로 할당만 해달라”는 뜻이라서 malloc(size)와 동일하게 처리*/
    if (ptr == NULL)
    {
        return mm_malloc(size);
    }

    /* size가 0이면 기존 블록을 해제하고 NULL 반환 */
    if (size == 0)
    {
        mm_free(ptr);
        return NULL;
    }

    /* 새 블록 할당 */
    newptr = mm_malloc(size);
    if (newptr == NULL)
    {
        /* 새 할당 실패 */
        return NULL;
    }

    /* 기존 payload 최대치(블록크기 - 헤더/푸터 8바이트) 
    기존 payload 크기와 새 요청 크기 중 작은 쪽만 복사
    왜냐하면:
    기존 데이터가 40바이트 있고
    새 요청이 100바이트면
    → 기존 40바이트만 복사 가능

    반대로:

    기존 데이터가 40바이트 있고
    새 요청이 8바이트면
    → 8바이트만 복사해야 함
    */
    copySize = GET_SIZE(HDRP(ptr)) - DSIZE;

    /* 요청 크기보다 많이 복사하지 않도록 제한 */
    if (size < copySize)
    {
        copySize = size;
    }

    /* 기존 데이터 복사 */
    memcpy(newptr, ptr, copySize);
    /* 이전 블록 해제 */
    mm_free(ptr);
    /* 새 블록 반환 */
    return newptr;
}

/*
 * extend_heap
 * - 힙을 words 워드만큼 늘리고 새 free 블록을 만든다.
 */
static void *extend_heap(size_t words)
{
    /* 확장된 영역의 payload 포인터 */
    char *bp;
    /* 실제 바이트 크기 */
    size_t size;

    /* 8바이트 정렬을 위해 워드 수를 짝수로 맞춘다. */
    size = (words % 2) ? (words + 1) * WSIZE : words * WSIZE;

    /* mem_sbrk로 힙 확장 */
    if ((long)(bp = mem_sbrk((int)size)) == -1)
    {
        /* 확장 실패 */
        return NULL;
    }

    /* 새 free 블록 헤더 기록 */
    PUT(HDRP(bp), PACK(size, 0));
    /* 새 free 블록 푸터 기록 */
    PUT(FTRP(bp), PACK(size, 0));
    /* 새 에필로그 헤더 기록 */
    PUT(HDRP(NEXT_BLKP(bp)), PACK(0, 1));

    /* 필요하면 이전 free 블록과 병합 */
    return coalesce(bp);
}

/*
 * coalesce
 * - 이전/다음 블록의 free 여부에 따라 병합한다.
 */
static void *coalesce(void *bp)
{
    /* 이전 블록의 푸터를 읽어, 그 블록이 할당인지(1) free인지(0) 확인 */
    size_t prev_alloc = GET_ALLOC(FTRP(PREV_BLKP(bp)));
    /* 다음 블록의 헤더를 읽어 할당 여부 확인 */
    size_t next_alloc = GET_ALLOC(HDRP(NEXT_BLKP(bp)));
    /* 현재 블록 크기 */
    size_t size = GET_SIZE(HDRP(bp));

    /* Case 1: 양옆 모두 할당 => 병합 없음 */
    if (prev_alloc && next_alloc)
    {
        return bp;
    }
    /* Case 2: 다음만 free => 현재+다음 병합 */
    else if (prev_alloc && !next_alloc)
    {
        /* 다음 블록 크기 누적 */
        size += GET_SIZE(HDRP(NEXT_BLKP(bp)));
        /* 병합 결과 헤더 갱신 */
        PUT(HDRP(bp), PACK(size, 0));
        /* 병합 결과 푸터 갱신 */
        PUT(FTRP(bp), PACK(size, 0));
    }
    /* Case 3: 이전만 free => 이전+현재 병합 */
    else if (!prev_alloc && next_alloc)
    {
        /* 이전 블록 크기 누적 */
        size += GET_SIZE(HDRP(PREV_BLKP(bp)));
        /* 병합 결과 푸터 갱신(현재 블록 끝) */
        PUT(FTRP(bp), PACK(size, 0));
        /* 병합 결과 헤더 갱신(이전 블록 시작) */
        PUT(HDRP(PREV_BLKP(bp)), PACK(size, 0));
        /* 병합 블록 시작점으로 포인터 이동 */
        bp = PREV_BLKP(bp);
    }
    /* Case 4: 양옆 모두 free => 3블록 병합 */
    else
    {
        /* 이전+현재+다음 전체 크기 계산 */
        size += GET_SIZE(HDRP(PREV_BLKP(bp))) + GET_SIZE(HDRP(NEXT_BLKP(bp)));
        /* 병합 헤더 기록(이전 블록 시작점) */
        PUT(HDRP(PREV_BLKP(bp)), PACK(size, 0));
        /* 병합 푸터 기록(다음 블록 끝점) */
        PUT(FTRP(NEXT_BLKP(bp)), PACK(size, 0));
        /* 병합 블록 시작점으로 이동 */
        bp = PREV_BLKP(bp);
    }

    /* 병합 결과 블록 포인터 반환 */
    return bp;
}

/*
 * find_fit
 * - 힙을 처음부터 순회하여 first-fit 블록을 찾는다.
 */
static void *find_fit(size_t asize)
{
    /* 순회 포인터 */
    void *bp;

    /* 에필로그(크기 0) 전까지 순회 */
    for (bp = heap_listp; GET_SIZE(HDRP(bp)) > 0; bp = NEXT_BLKP(bp))
    {
        /* free이고 요청 크기 이상이면 즉시 반환 */
        if (!GET_ALLOC(HDRP(bp)) && (asize <= GET_SIZE(HDRP(bp))))
        {
            return bp;
        }
    }

    /* 못 찾으면 NULL */
    return NULL;
}

/*
 * place
 * - 선택된 free 블록에 asize를 배치한다.
 * - 남는 공간이 충분하면 분할한다.
 */
static void place(void *bp, size_t asize)
{
    /* 현재 free 블록 전체 크기 */
    size_t csize = GET_SIZE(HDRP(bp));

    /* 남는 크기가 최소 블록(16바이트) 이상이면 분할 */
    if ((csize - asize) >= (2 * DSIZE))
    {
        /* 앞부분을 할당 블록으로 설정 */
        PUT(HDRP(bp), PACK(asize, 1));
        /* 앞부분 푸터도 할당으로 설정 */
        PUT(FTRP(bp), PACK(asize, 1));

        /* 포인터를 뒤쪽 남은 영역으로 이동 */
        bp = NEXT_BLKP(bp);
        /* 뒤쪽 남은 영역을 free 블록으로 설정(헤더) */
        PUT(HDRP(bp), PACK(csize - asize, 0));
        /* 뒤쪽 남은 영역을 free 블록으로 설정(푸터) */
        PUT(FTRP(bp), PACK(csize - asize, 0));
    }
    else
    {
        /* 분할 이득이 없으면 블록 전체를 할당 */
        PUT(HDRP(bp), PACK(csize, 1));
        /* 푸터도 할당으로 설정 */
        PUT(FTRP(bp), PACK(csize, 1));
    }
}