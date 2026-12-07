# Wyniki: rozpoznawanie angielskiej mowy

Wygenerowane przez `python eval/asr_benchmark.py report`; metoda w nagłówku `eval/asr_benchmark.py`.

## Na żywo i dokładność

| Konfiguracja | Słowo na ekranie po (mediana / 90 %) | Procesor w czasie filmu | Błędne słowa (WER, średnio) |
|---|---|---|---|
| FastConformer 480 ms, jedno przejście | 0,93 s / 1,17 s | 18 % jednego rdzenia | 17,8 % |
| FastConformer 80 ms (--fast), jedno przejście | 0,61 s / 0,79 s | 53 % jednego rdzenia | 16,6 % |
| k2 Zipformer, jedno przejście | 0,83 s / 0,99 s | 25 % jednego rdzenia | 30,0 % |
| FastConformer + Parakeet TDT 0.6B v2 (int8) | 0,93 s / 1,17 s (poprawka do ok. 1 s później) | 63 % jednego rdzenia | 11,4 % |
| FastConformer + Parakeet Ultra (int8), domyślnie | 0,93 s / 1,17 s (poprawka do ok. 1 s później) | 62 % jednego rdzenia | 10,6 % |

## WER według zbioru

| Konfiguracja | LibriSpeech clean (audiobooki) | LibriSpeech other (trudniejsze) | VoxPopuli (Parlament Europejski) | AMI (zebrania) | Earnings-22 (telekonferencje, akcenty) | People's Speech (różne nagrania) |
|---|---|---|---|---|---|---|
| FastConformer 480 ms, jedno przejście | 5,5 % | 10,1 % | 14,4 % | 26,4 % | 20,4 % | 30,0 % |
| FastConformer 80 ms (--fast), jedno przejście | 4,2 % | 9,1 % | 14,5 % | 23,8 % | 20,0 % | 28,1 % |
| k2 Zipformer, jedno przejście | 4,4 % | 8,4 % | 25,4 % | 45,6 % | 51,3 % | 45,0 % |
| FastConformer + Parakeet TDT 0.6B v2 (int8) | 2,5 % | 3,9 % | 12,5 % | 15,2 % | 13,2 % | 20,9 % |
| FastConformer + Parakeet Ultra (int8), domyślnie | 2,4 % | 4,8 % | 11,4 % | 13,0 % | 12,2 % | 20,1 % |

Każdy zbiór: 300 wypowiedzi z ręczną transkrypcją. Komputer: Ryzen 5 7600X, 2 wątki.
