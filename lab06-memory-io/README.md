Lab 6. Віртуальна пам'ять, File Descriptors та I/O

Linux 6.18 x86_64 (хмарний контейнер, не GitHub Codespace), GCC 13.3.0, strace 6.8.
Збірка: `gcc -Wall -Wextra program.c -o program`

1. Адреси (memory_layout.c)

| Об'єкт | Run 1 | Run 2 | Run 3 |
|---|---|---|---|
| function | 0x559dd08c91c9 | 0x5595e472c1c9 | 0x559fc86a91c9 |
| initialized global | 0x559dd08cc010 | 0x5595e472f010 | 0x559fc86ac010 |
| uninitialized global | 0x559dd08cc01c | 0x5595e472f01c | 0x559fc86ac01c |
| static | 0x559dd08cc014 | 0x5595e472f014 | 0x559fc86ac014 |
| heap allocation | 0x559e0cfa82a0 | 0x5595fbad62a0 | 0x559fde97d2a0 |
| local variable | 0x7ffcf68c1d7c | 0x7ffee0c5274c | 0x7fff27e9ecdc |

- Близько одна до одної: дві глобальні та static змінні (різниця в кілька байтів). Функція — поруч, у тому самому образі executable.
- Heap має схожий префікс (0x559...), але лежить помітно вище глобальних змінних.
- Stack — у зовсім іншій області (0x7ff...).
- Між запусками адреси різні через ASLR. Молодші 12 біт у function та глобальних змінних однакові, бо зсув усередині сторінки зберігається.

Це **virtual addresses** у address space процесу, а не фізичні адреси RAM.

2. Memory map (memory_maps.c, PID 364)

| Об'єкт | Адреса | Mapping | Права |
|---|---|---|---|
| main | 0x559fcbd07229 | 559fcbd07000-559fcbd08000 memory_maps | r-xp |
| global | 0x559fcbd0a010 | 559fcbd0a000-559fcbd0b000 memory_maps | rw-p |
| heap | 0x55a009b4b2a0 | 55a009b4b000-55a009b6c000 [heap] | rw-p |
| stack | 0x7ffdee16e67c | 7ffdee14f000-7ffdee174000 [stack] | rw-p |

Shared libraries: `7f367be28000-7f367bfb1000 r-xp .../libc.so.6`, а також `ld-linux-x86-64.so.2`.
Heap та stack адреси лежать усередині відповідних ranges. Початок range включається, кінець — ні.

**Memory protection.** Код лише читається та виконується, тому право запису не потрібне: це не дає помилці чи атаці змінити інструкції. Дані читаються й змінюються, але не виконуються: це ускладнює запуск впровадженого коду. Принцип — мінімально потрібні права (W^X).

3. Page size
Фактичне значення: **4096 bytes** (`getconf PAGE_SIZE` і `page_size`).

Для `global_initialized` = 0x559dd08cc010 (Run 1):
- Virtual Page Number = A / 4096 = 0x559dd08cc (22982494412)
- Offset = A % 4096 = 0x010 (16)

4. heap_growth.c

| | VmSize | VmRSS |
|---|---|---|
| після malloc | 105112 kB | 1744 kB |
| після запису по сторінках | 105112 kB | 104140 kB |

`malloc` збільшив virtual address space, але фізичні сторінки майже не виділялися. Під час першого запису в кожну сторінку виникав page fault, ядро надавало frame, і VmRSS виріс приблизно на 100 MB (102396 kB). VmSize не змінився.

5. Invalid memory access
Програма вивела `About to access invalid memory` і завершилася з `Segmentation fault` (exit status 139 = 128 + 11).

```
--- SIGSEGV {si_signo=SIGSEGV, si_code=SEGV_MAPERR, si_addr=NULL} ---
+++ killed by SIGSEGV +++
```

Адреса 0 не відображена (SEGV_MAPERR). MMU не може її транслювати й генерує fault, ядро надсилає процесу SIGSEGV. Заборона відображати нульову сторінку дає змогу виявляти помилки з NULL pointer, а захист пам'яті не дозволяє процесу писати в пам'ять ядра чи інших процесів. Це **не** означає, що RAM зламана: це помилка програми.

6. Standard file descriptors
`standard_fds`: STDIN = 0, STDOUT = 1, STDERR = 2.

`ls -l /proc/PID/fd` для fd_observer у псевдотерміналі (`script`):
```
0 -> /dev/null
1 -> /dev/pts/0
2 -> /dev/pts/0
```
Без термінала, з перенаправленим stdout:
```
0 -> socket:[481]
1 -> .../o.txt
2 -> .../<файл журналу середовища>.output
```
0 — stdin, 1 — stdout, 2 — stderr. Дескриптор може вказувати на термінал, файл, socket, pipe або `/dev/null` — це залежить від того, хто запустив процес.

7. open_file.c: pathname vs fd
`Opened file descriptor: 3`, у `/proc/PID/fd`: `3 -> /tmp/l6/example.txt`.

FD 3, бо 0, 1, 2 вже зайняті, а `open()` повертає найменший вільний номер. Покладатися на значення 3 в коді не слід.
**Pathname** — ім'я файла у файловій системі. **File descriptor** — ціле число в таблиці конкретного процесу, що посилається на вже відкритий ресурс.

8. write_file.c та read_file.c
`Requested: 19 bytes`, `Written: 19 bytes`; `cat output.txt` → `Hello from write()`.

`message` знаходиться у virtual memory процесу (локальний масив на stack). `fd` — відкритий файл призначення, `size` — скільки байтів просимо записати. `write()` повертає кількість фактично записаних байтів або -1.

```
message[] (virtual memory) → write(fd, buffer, size) ══ Kernel ══ → File
```

`read()` повертає: >0 — кількість байтів, 0 — EOF, -1 — помилку.

9. File offset та lseek
| | First | Second |
|---|---|---|
| без lseek | [Compu] | [ter S] |
| з lseek(fd, 0, SEEK_SET) | [Compu] | [Compu] |

Без lseek другий read продовжує з offset 5. У репозиторії залишено версію з lseek.
**Sequential access** — читання поспіль від поточної позиції; **random access** — перехід у довільну позицію перед читанням чи записом.

10. strace для read_file
```
openat(AT_FDCWD, "input.txt", O_RDONLY) = 3
read(3, "Computer Systems", 16)         = 16
write(1, "Computer Systems", 16)        = 16
read(3, "\nOperating Syste", 16)        = 16
write(1, "\nOperating Syste", 16)       = 16
read(3, "ms\n", 16)                     = 3
write(1, "ms\n", 3)                     = 3
read(3, "", 16)                         = 0
close(3)                                = 0
```
Перші openat/read/close у повному trace належать динамічному завантажувачу (libc).

11. stdout та stderr
`./streams` виводить обидва рядки. `./streams > normal.txt` показує на екрані лише `Error output`, а `normal.txt` містить `Normal output`. Shell змінив ресурс дескриптора 1 до запуску програми; дескриптор 2 не змінився.

12. Buffering
Без `fflush` (вивід `DABC`):
```
write(1, "D", 1)   = 1
write(1, "ABC", 3) = 3
```
З `fflush(stdout)` (вивід `ABCD`):
```
write(1, "ABC", 3) = 3
write(1, "D", 1)   = 1
```
Три `printf` накопичились у stdio buffer і дали один `write`. Без `fflush` буфер скинуто лише при завершенні програми. `fflush` передає вміст буфера ядру негайно (але не гарантує запис на диск). У репозиторії залишено версію з `fflush`. strace перехоплював stdout не в інтерактивному терміналі; у терміналі stdout буферизується порядково, але без `\n` порядок буде таким самим.

13. file_copy.c
Реалізація — у [file_copy.c](file_copy.c): `open`/`read`/`write`/`close`, цикл для partial write, повтор при EINTR, обробка помилок. Додатково: destination відкривається без `O_TRUNC`, перевіряється, що це не той самий файл, і лише потім викликається `ftruncate` — інакше `file_copy a a` знищив би вміст.

| Перевірка | Результат |
|---|---|
| текст: `cmp source.txt destination.txt` | status 0 |
| binary: `cmp file_copy copy` | status 0 |
| без аргументів | Usage, status 1 |
| source не існує | open source: No such file or directory, status 1 |
| недоступний destination | open destination: No such file or directory, status 1 |
| source = destination | відмова, status 1, файл не пошкоджено |

Помилки read/write/close обробляються в коді, але штучно не відтворювались.

Текст і binary копіюються однаково, бо `read`/`write` працюють із байтами й не інтерпретують їх.

strace
```
openat(AT_FDCWD, "source.txt", O_RDONLY) = 3                 // open(argv[1])
openat(AT_FDCWD, "destination.txt", O_WRONLY|O_CREAT, 0644) = 4  // open(argv[2])
read(3, "Operating Systems\nComputer Archi"..., 4096) = 40   // read у циклі
write(4, "Operating Systems\nComputer Archi"..., 40) = 40    // write_all
read(3, "", 4096) = 0                                        // EOF → break
close(3) = 0
close(4) = 0
```

14. Data path
```
SOURCE FILE
     │ read()
═════▼════════ Kernel (page cache) ══
     │ копіювання в user space
Process Virtual Memory: buffer[4096]
     │ write()
═════▼════════ Kernel (page cache) ══
     │ відкладений запис
DESTINATION FILE
```

**Інтеграційне пояснення `read(fd, buffer, sizeof(buffer))`.** `buffer` — ділянка virtual memory процесу (на stack), що займає одну або дві pages. `read` — system call: CPU переходить у режим ядра. Kernel за file descriptor знаходить відкритий файл і поточний offset, отримує дані (з page cache або пристрою) і копіює їх за virtual address `buffer`. MMU транслює адреси через page table; якщо сторінка ще не має frame, page fault обробляється прозоро. Якщо адреса недійсна, `read` повертає -1 з `EFAULT`. Результат — кількість прочитаних байтів.

15. Контрольні питання:

1. **Virtual address** — адреса, яку використовує процес; транслюється у фізичну.
2. Physical address вказує на місце в RAM; virtual має сенс лише в address space процесу.
3. **Virtual address space** — усі virtual addresses, доступні процесу, з їхніми mappings.
4. Кожен процес має власні page tables, тому однакова virtual address може вести до різних frames.
5. **Page** — блок virtual memory фіксованого розміру (тут 4096 байтів).
6. **Page frame** — блок physical memory такого самого розміру.
7. **Page table** — структура відображення pages на frames з правами доступу.
8. **MMU** апаратно транслює адреси та перевіряє права.
9. **TLB** — кеш недавніх трансляцій адрес.
10. TLB miss — трансляції немає в кеші, її беруть із page table. Page fault — page table не дозволяє виконати доступ, і втручається ядро.
11. **Page fault** — виняток при зверненні до невідображеної сторінки або з порушенням прав.
12. Ні: demand paging, copy-on-write та завантаження зі swap — нормальні випадки.
13. Процес бачить лише свої mappings; чужі frames недосяжні без явного спільного відображення.
14. r — читання, w — запис, x — виконання.
15. Інструкції зазвичай не змінюються, а заборона запису захищає від пошкодження.
16. `malloc` резервує virtual memory; фізичні frames часто виділяються при першому доступі.
17. **File descriptor** — невелике невід'ємне ціле, що позначає відкритий I/O ресурс процесу.
18. Pathname називає файл; fd посилається на конкретне відкриття з offset і режимом.
19. 0 — stdin, 1 — stdout, 2 — stderr.
20. `open()` відкриває (за потреби створює) файл і повертає fd.
21. `read()` повертає кількість байтів, 0 або -1.
22. End of file (при ненульовому розмірі запиту).
23. `write()` повертає кількість записаних байтів або -1.
24. Успішний виклик може записати лише частину (сигнал, pipe, socket, брак місця), решту треба дописати.
25. **File offset** — поточна позиція у відкритому файлі.
26. `lseek()` змінює offset.
27. `FILE *` — об'єкт C library з буфером і станом поверх fd; fd — число, з яким працює ядро.
28. `printf` спершу пише в буфер.
29. **Buffering** — накопичення даних, щоб зменшити кількість system calls.
30. `fflush()` передає вміст вихідного stdio buffer ядру.
31. Shell перепризначає fd 1 до `exec`, а програма так само пише в 1.
32. Вона копіює байти без інтерпретації.
33. У virtual memory процесу (тут stack); фізично — у frames RAM (під час копіювання), які визначає page table.
34. Fd визначає ресурс, system call передає запит ядру, ядро переносить дані між ресурсом і virtual memory процесу з перевіркою доступу.

Висновок
Процес працює з пам'яттю та I/O через абстракції ОС. Адреси є віртуальними й змінюються між запусками; фізична пам'ять виділяється за потреби, що видно зі зростання VmRSS при незмінному VmSize. Захист пам'яті зупиняє некоректний доступ сигналом SIGSEGV. File descriptors дають однаковий інтерфейс для файлів, терміналів і redirection, а коректна програма мусить обробляти EOF, partial writes та помилки.