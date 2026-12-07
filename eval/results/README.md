# Wyniki: rozpoznawanie angielskiej mowy

Wygenerowane przez `python eval/asr_benchmark.py report`; opis metody w nagłówku
`eval/asr_benchmark.py`. WER = odsetek błędnych słów (mniej = lepiej), po normalizacji Whisper.
Każdy zbiór: 300 wypowiedzi z ręczną transkrypcją, podanych programowi jako jeden plik
(tą samą drogą co dźwięk z filmu).

## WER według zbioru

| Konfiguracja | LibriSpeech clean (audiobooki) | LibriSpeech other (trudniejsze) | VoxPopuli (Parlament Europejski) | AMI (zebrania) | Earnings-22 (telekonferencje, akcenty) | People's Speech (różne nagrania) | **Średnio** |
|---|---|---|---|---|---|---|---|
| FastConformer 480 ms, jedno przejście | 5,5 % | 10,1 % | 14,4 % | 26,4 % | 20,4 % | 30,0 % | **17,8 %** |
| FastConformer 80 ms (--fast), jedno przejście | 4,2 % | 9,1 % | 14,5 % | 23,8 % | 20,0 % | 28,1 % | **16,6 %** |
| k2 Zipformer, jedno przejście | 4,4 % | 8,4 % | 25,4 % | 45,6 % | 51,3 % | 45,0 % | **30,0 %** |
| FastConformer + Parakeet TDT 0.6B v2 (int8) | 2,5 % | 3,9 % | 12,5 % | 15,2 % | 13,2 % | 20,9 % | **11,4 %** |
| FastConformer + Parakeet Ultra (int8), domyślnie | **2,4 %** | 4,8 % | **11,4 %** | **13,0 %** | **12,2 %** | **20,1 %** | **10,6 %** |
| FastConformer + Parakeet v2 fp16 na karcie graficznej | 2,4 % | **3,8 %** | 12,4 % | 13,9 % | 13,4 % | 21,2 % | **11,2 %** |

## Błędy razem i szybkość

| Konfiguracja | Słowa w transkrypcji | Podstawienia | Pominięte | Wstawione | WER razem | RTF (wszystkie zbiory) | RTF (sam pomiar szybkości, AMI) | × szybciej niż czas rzeczywisty |
|---|---|---|---|---|---|---|---|---|
| FastConformer 480 ms, jedno przejście | 30454 | 1786 | 2476 | 659 | 16,2 % | 0,046 | 0,043 | 23× |
| FastConformer 80 ms (--fast), jedno przejście | 30454 | 2071 | 1734 | 816 | 15,2 % | 0,116 | 0,114 | 9× |
| k2 Zipformer, jedno przejście | 30454 | 4244 | 2654 | 1325 | 27,0 % | 0,037 | 0,037 | 27× |
| FastConformer + Parakeet TDT 0.6B v2 (int8) | 30454 | 1295 | 915 | 1016 | 10,6 % | 0,126 | 0,136 | 7× |
| FastConformer + Parakeet Ultra (int8), domyślnie | 30454 | 1308 | 859 | 888 | 10,0 % | 0,121 | 0,136 | 7× |
| FastConformer + Parakeet v2 fp16 na karcie graficznej | 30454 | 1255 | 939 | 1012 | 10,5 % | 0,058 | 0,062 | 16× |

![WER i szybkość](wer_szybkosc.png)

RTF = czas pracy / czas dźwięku (2 wątki; Ryzen 5 7600X, Radeon RX 7900 GRE). Kolumna
„wszystkie zbiory” była mierzona razem z innymi zadaniami na komputerze; „sam pomiar
szybkości” to osobny przebieg na AMI, gdy nic innego nie liczyło.
