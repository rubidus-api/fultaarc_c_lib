**한국어** | [English](README.md) — **FultaArc v0.2.1** — [Pages](https://rubidus-api.github.io/fultaarc_c_lib/) — [PDF(en)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-en.pdf) · [PDF(ko)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-ko.pdf) · [HTML(en)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-en-html.zip) · [HTML(ko)](https://github.com/rubidus-api/fultaarc_c_lib/releases/download/v0.2.1/FultaArc-manual-v0.2.1-ko-html.zip)

# FultaArc

18가지 압축·스트림 형식을 읽고 ZIP과 7z를 쓰고 편집하는 MIT 라이선스의 C23 라이브러리입니다.

## 왜 만들었나

사람들이 주고받는 압축 파일을 여는 프로그램은 ZIP뿐 아니라 RAR, ALZ, EGG, LHA, 오래된 CAB도 만납니다. 이 가운데 일부는 허용적 라이선스로 쓸 수
있는 명세와 라이브러리가 없었습니다. FultaArc는 이런 형식을 자체 디코더로 읽고, [각 디코더를 어떻게 만들었는지](docs/provenance/README.md)를 공개합니다.
무엇을 읽었고, 무엇을 관찰했고, 무엇을 배제했는지 적었습니다.

## 설치

```sh
git clone https://github.com/rubidus-api/fultaarc_c_lib && cd fultaarc_c_lib
make SAN="" OPT="-O2 -DNDEBUG"        # build/host/libfultaarc.a; C23을 지원하는 GCC나 Clang, GNU make
cc -std=c23 -O2 -Iinclude app.c build/host/libfultaarc.a -lm -lpthread -o app
```

헤더는 `fulta/arc.h` 하나입니다. 따로 설치할 것은 없으며, 쓰는 라이브러리는 `vendor/`에 있습니다. 그냥 `make`는 AddressSanitizer와
UndefinedBehaviorSanitizer를 켜고 빌드하므로, 그 라이브러리를 링크하는 프로그램에도 같은 옵션이 필요합니다.

## 사용 예

```c
#include "fulta/arc.h"
#include <stdio.h>

int main(int argc, char **argv) {
    fulta_arc_t *arc = NULL;
    fulta_arc_err_t e = argc > 1 ? fulta_arc_open_file(argv[1], NULL, &arc) : FULTA_ARC_ERR_INVALID_ARG;
    if (e) { fprintf(stderr, "%s\n", fulta_arc_strerror(e)); return 1; }
    for (size_t i = 0; i < fulta_arc_count(arc); i++) {
        const fulta_arc_entry_t *en = fulta_arc_entry(arc, i);
        fulta_arc_damage_t d;
        e = fulta_arc_test(arc, i, &d);
        printf("%-4s %-16s %7llu  %-10s %s\n", fulta_arc_format_name(fulta_arc_format(arc)), en->name,
               (unsigned long long)en->size, en->method, fulta_arc_strerror(e));
    }
    fulta_arc_close(arc);
    return 0;
}
```

프로젝트의 테스트 파일에 돌린 출력입니다.

```
ALZ  01.jpg              3000  Deflate    ok
ALZ  02.jpg             20000  Deflate    ok
ALZ  03.jpg               700  Deflate    ok
ALZ  tiny.txt               4  Deflate    ok
ALZ  ComicInfo.xml         41  Deflate    ok
```

풀기, 암호, 분할 파일, 스트림, 쓰기, 편집의 온전한 예제는 [매뉴얼](https://rubidus-api.github.io/fultaarc_c_lib/ko/index.html)에 있습니다.

## 읽고 쓰는 형식

| 형식 | 읽기 | 쓰기 |
|---|---|---|
| ZIP | Store, Deflate, Deflate64, BZip2, LZMA, xz, PPMd, Zstandard, Shrink, Reduce, Implode; ZipCrypto, WinZip AES, PKWARE AES; Zip64, 분할 | Store, Deflate, BZip2, LZMA, PPMd, Zstandard; WinZip AES; 분할; 편집 |
| 7z | 7-Zip 25.01의 모든 코더와 필터, Zstandard, BCJ2, AES, 이름 암호화, 솔리드, 분할 | Copy, LZMA, LZMA2, Deflate, BZip2, PPMd, 필터, AES, 이름 암호화, 분할; 편집 |
| RAR 1.4~7.0 | 모든 세대, 솔리드, 분할, 자동 풀림. 1.4, 1.5, 3, 4, 5 이후의 암호화(2.0 / 2.6은 안 됨) | 쓰지 않음 |
| ALZ, EGG | Deflate, BZip2, LZMA, AZO; ZipCrypto, AES, LEA; 분할, 자동 풀림 | 쓰지 않음 |
| LHA/LZH, CAB | `-lh0-`~`-lh7-`, LArc, PMarc; MSZIP, LZX, Quantum, 세트 | 쓰지 않음 |
| tar, cpio, ar, ISO 9660, UDF | pax, GNU, v7; Joliet, Rock Ridge, zisofs | 쓰지 않음 |
| gzip, bzip2, xz, zstd, lzip, compress | 단독 파일과 tar를 감싼 것 | 쓰지 않음 |

- **파이프와 다운로드에서 읽기:** `fulta_arc_stream_*`는 tar와 압축된 tar를 앞에서부터 읽으며, 메모리가 파일 크기에 따라 늘지 않습니다.
- **여러 스레드로 풀기:** `options.threads`를 주면 xz 블록, lzip 멤버, zstd 프레임, bzip2 스트림과 블록, BGZF, 7z의 LZMA2(사전 리셋 사이)를 나누어
  풉니다. 출력과 오류는 한 스레드일 때와 같습니다.
- **손상된 파일:** 호출마다 거부할지 되는 데까지 풀지 고르고, 어디까지 검증되었는지 알려 줍니다.
- **믿을 수 없는 파일:** 이름이 폴더 밖을 가리키지 못하고, `max_dictionary`와 `max_memory`가 할당을 제한하며, 모든 메모리를 호출자가 준
  할당자에서 받을 수 있습니다.

## 하지 않는 것

- RAR, ALZ, EGG, LHA, CAB을 쓰지 않고, 암호화된 파일을 편집하지 않습니다.
- RAR 3의 표준 필터가 아닌 프로그램을 실행하지 않고, metadata나 sparable 파티션이 있는 UDF를 읽지 않습니다.
- 멤버가 하나인 gzip과 스트림이 하나인 7z의 LZMA는 한 스레드로 풉니다.

## 상태

0.2.1입니다. 릴리스마다 Linux x86-64에서 GCC 14로 AddressSanitizer와 UndefinedBehaviorSanitizer를, clang으로 ThreadSanitizer와 libFuzzer를 돌리고,
Windows x64 빌드를 Windows 11에서 실행합니다. 빅엔디언, 32비트, ARM, macOS에서는 시험하지 않았습니다. 1.0 전에는 부 버전 사이에 API가 바뀔 수 있으며
변경 이력에 적습니다.

## 문서

- 매뉴얼: [웹판](https://rubidus-api.github.io/fultaarc_c_lib/ko/index.html), 릴리스마다 PDF.
- [오프라인 포맷 명세·C99 디코더 (단일 HTML)](https://rubidus-api.github.io/fultaarc_c_lib/ko/spec/index.html): 클린룸 8종 포맷 명세, SVG/Canvas 도해, SHA-256 출처 앵커, 검증된 ISO C99 디코더 (`MIT OR BSD-2-Clause` 듀얼 라이선스, `libarchive` 호환).
- [출처 기록](docs/provenance/README.md): 디코더를 만든 과정. [서드파티 고지](THIRD_PARTY_NOTICES.md).
- [변경 이력](CHANGELOG.md). [RAR 1.5 암호를 밝힌 과정](docs/provenance/rar/15/enc/README.md)과, v0.1.4에 첨부된
  [재현 가능한 증거](https://github.com/rubidus-api/fultaarc_c_lib/releases/tag/v0.1.4).

## 빌드와 시험

| 명령 | 하는 일 |
|---|---|
| `make` | sanitizer를 켠 `build/host/libfultaarc.a` |
| `make test` | 테스트. 비공개 테스트 파일이 필요한 것은 건너뜁니다 |
| `make deep` | ThreadSanitizer와 짧은 libFuzzer 실행 (clang) |
| `make win64` | mingw-w64로 Windows x64 라이브러리 |
| `make bench` | 최적화한 라이브러리와 시간 측정 도구 |

## 라이선스

[MIT](LICENSE). 포함된 라이브러리는 각자의 허용적 라이선스를 따릅니다: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
