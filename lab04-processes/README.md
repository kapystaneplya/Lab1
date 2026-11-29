# Lab 4. Processes: PID, system calls, fork, exec, wait

Середовище: GitHub Codespaces, Ubuntu 24.04, gcc 13.3.0, strace 6.8, x86-64.

Скомпільовані executable files до репозиторію не потрапляють (їх виключено в `.gitignore`). Крім файлів із рекомендованої структури, для експериментів я написав кілька допоміжних програм: `new_program.c` і `exec_pid.c` (щоб перевірити PID після exec), `zombie_fixed.c` (варіант zombie-експерименту з `wait()`), `fork2.c` і `fork3.c` (щоб порахувати processes після кількох `fork()` поспіль).

Програми, які засинають, я запускав у фоновому режимі (`&`), щоб не відкривати ще один термінал, а стежив за ними через `$!` і `/proc`.

## 1. PID / PPID для декількох instances

Три екземпляри `process_info` були запущені одночасно:

| Instance | PID | PPID |
|---|---|---|
| Process 1 | 6287 | 1103 |
| Process 2 | 6288 | 1103 |
| Process 3 | 6289 | 1103 |

В усіх трьох PPID дорівнює 1103 — це PID мого shell (команда `echo $$` вивела 1103). Отже, батьківським процесом для всіх трьох є shell.

`process_info` як executable — це просто файл на диску (`file` показує: ELF 64-bit LSB pie executable, x86-64). PID файлу не належить: його отримує кожен окремий запуск. З одного executable вийшло три різні PID, тому що ОС створила з однієї програми три незалежні processes. **Program** — це файл із кодом, а **process** — запущений екземпляр цієї програми зі своїм PID, пам'яттю та станом.

## 2. Аналіз `/proc/PID`

Дані для запущеного `process_info` (PID 5601):

| Інформація | Результат |
|---|---|
| Process name | process_info |
| PID | 5601 |
| PPID | 1103 (shell) |
| State | S (sleeping) |
| Executable | /workspaces/c-labs/labs/lab04-processes/process_info |

Також:

- `cmdline` → `./process_info`;
- `maps` відображає області address space процесу: сегменти самого executable (`r--p`, `r-xp`, `rw-p`), `[heap]`, `libc.so.6`, `ld-linux-x86-64.so.2` та `[stack]`;
- після завершення процесу звернення до `/proc/PID` повертало `No such file or directory`. Уперше це вийшло випадково: процес спить лише 30 секунд, а я вводив команди з перервами. Удруге я перевірив це свідомо — після `kill` каталог уже зник.

`/proc/PID` — це не сам process, а лише інтерфейс, через який ядро дає змогу бачити його стан. Саме тому після завершення process каталог пропадає.

## 3. `write()` через strace

```
$ strace -e write ./hello
write(1, "Hello from process!\n", 20Hello from process!
)   = 20
+++ exited with 0 +++
```

Перший аргумент `1` — file descriptor stdout, другий — буфер із рядком, третій `20` — кількість bytes. Значення після `=` — те, що повернув виклик (записано 20 bytes). Повний вивід `strace ./hello` займає 37 рядків (завантаження loader і libc, mmap тощо), а наприкінці наша програма викликає `write` і `exit_group(0)`. Отже, `printf()` проходить такий ланцюжок: C library → system call `write` → kernel → stdout.

Програма `output.c` (використовує і `printf`, і `write`):

```
$ strace -e write ./output          (термінал)
write(1, "Output using printf\n", 20) = 20
write(1, "Output using write\n", 19) = 19

$ strace -e write ./output 2>&1 | cat          (stdout у pipe)
write(1, "Output using write\n", 19) = 19
write(1, "Output using printf\n", 20) = 20
```

`printf()` — функція бібліотеки C, яка працює через буфер, а `write()` — лише тонка обгортка над system call. Коли stdout виводиться в термінал, буферизація відбувається порядково, тож `printf` записав рядок відразу. Коли ж stdout спрямовано в pipe, буфер скидається повністю лише наприкінці, тому `printf` віддав свій рядок тільки під час завершення програми — і порядок рядків змінився. З цього видно, що один `printf()` не обов'язково означає один `write` у той самий момент.

## 4. Результат fork() experiment

```
$ ./fork_basic
Before fork: PID=9561
PARENT: PID=9561, child PID=9562, fork returned=9562
CHILD: PID=9562, PPID=9561, fork returned=0
```

Parent PID = 9561, Child PID = 9562, Child PPID = 9561.

Після п'яти запусків підряд стало видно, що ні порядок виводу, ні навіть PPID у child не гарантовані. Тричі з п'яти child показав `PPID=1`: parent встигав завершитися першим, і child переходив під опіку процесу з PID 1. У двох інших запусках PPID дорівнював PID parent. Це доводить, що після `fork()` parent і child — незалежні processes, а черговість їхнього виконання визначає scheduler.

`strace -f -e trace=process ./fork_basic`:

```
clone(child_stack=NULL, flags=CLONE_CHILD_CLEARTID|CLONE_CHILD_SETTID|SIGCHLD ..., child_tidptr=...) = 10872
[pid 10871] exit_group(0)               = ?
[pid 10871] +++ exited with 0 +++
exit_group(0)                           = ?
```

Тут видно, що C-функція `fork()` насправді використовує system call `clone`, а не `fork` — тобто назва функції в API і назва виклику ядра можуть не збігатися. Число `10872` — це PID child.

## 5. Пояснення значень, що повертає `fork()`

- До виклику `fork()` був 1 process, після успішного виклику їх 2 (parent і child).
- Parent отримує від `fork()` PID child (`pid > 0`, у моєму запуску це 9562).
- Child отримує `0`.
- Рядок `pid_t pid = fork();` виконується один раз, але повертається з нього двічі — окремо в parent і окремо в child. Обидва processes продовжують роботу з цього місця, кожен зі своїм значенням `pid`, і умова `if (pid == 0)` розводить їх по різних гілках.

```
Process
   │
 fork()
   │
 ┌─┴──────────┐
 ▼            ▼
Parent       Child
pid > 0      pid == 0
```

## 6. Результат `fork_memory.c`

Прогноз 1 (fork_memory):
а) child виведе 200: після fork у нього є власна копія value, яку він сам змінює на 200.
б) parent виведе 300: він змінює на 300 свою копію.
в) адреси &value збігатимуться, бо це virtual addresses, кожна у власному address space свого process.

Результат:

```
Before fork: value=100, address=0x593e2580e010
PARENT: PID=10354 value=300 address=0x593e2580e010
CHILD:  PID=10355 value=200 address=0x593e2580e010
```

У другому запуску всі адреси стали іншими (`0x603e8a04f010`), але в parent і child вони знову збігалися.

Прогноз підтвердився:

- child вивів 200 (parent — 300);
- адреси `&value` у parent і child **однакові**.

Після `fork()` у parent і child окремі address spaces, тому зміна `value` в parent ніяк не вплинула на child, і навпаки. Те, що в двох processes однакова virtual address, не означає, що вони працюють з одним і тим самим місцем у пам'яті: у кожного process своя таблиця відображення адрес (це стосується теми virtual memory). Через ASLR база змінюється від запуску до запуску, але між parent і child вона однакова.

## 7. `wait()` та exit status

```
$ ./wait_basic
PARENT: waiting for child 11686
CHILD: working...
CHILD: finished
PARENT: child finished
PARENT: child exit status = 42
```

Поки триває `wait()`, parent заблокований і нічого не робить, доки child не завершиться. Через це рядок `PARENT: child finished` виводиться тільки після `CHILD: finished`. **42** — це не PID, а exit status child (значення з `return 42`). `wait()` записує в `status` закодоване значення, тому для його розбору потрібні макроси: `WIFEXITED(status)` перевіряє, чи child завершився штатно, а `WEXITSTATUS(status)` дістає сам код завершення.

У `launcher` і `process_runner` exit status також відображається: `false` повертає 1, `date` — 0, а для неіснуючої програми (`no_such_program`) після повідомлення `execlp: No such file or directory` статус дорівнює 1.

## 8. Результат exec() experiment

```
$ ./exec_basic
Before exec: PID=12303
Hello from exec!
```

`perror("execlp")` так і не виконався: якщо `exec()` спрацював успішно, він замінює program image поточного process, і старий код більше не виконується.

Перевірка PID (`exec_pid` запускає `new_program`):

```
Before exec: PID=13156
New program PID=13156
```

| Before exec PID | After exec PID |
|---|---|
| 13156 | 13156 |

Висновок: exec не створює нового process (**new process? NO**), натомість запускає нову програму (**new program? YES**), і PID при цьому не змінюється (**same PID? YES**).

## 9. Схема fork → exec → wait

Фактичний запуск `./fork_exec`:

```
PARENT: PID=14709
PARENT: created child PID=14710
CHILD before exec: PID=14710
Program started by child
PARENT: child completed
```

```
Parent
  │
fork()
  │
┌─┴──────────────┐
│                │
Parent         Child
│                │
│              exec()
│                │
wait()          echo
│                │
│              exit
│                │
◄────────────────┘
│
continue
```

- `fork()` створює child як копію parent.
- `exec()` підміняє програму в child (PID залишається тим самим, але тепер виконується `echo`).
- `wait()` змушує parent дочекатися, поки child завершиться, і отримати його exit status.

## 10. Результат zombie experiment

```
$ ./zombie &
PARENT: PID=17529, child=17531
CHILD: PID=17531, exiting now
$ ps -o pid,ppid,state,cmd --ppid 17529
    PID    PPID S CMD
  17531   17529 Z [zombie] <defunct>
```

Child (17531) вже завершив роботу, але parent (17529) спить і `wait()` не викликав. Тому child перебуває у стані `Z` (zombie, `<defunct>`), а parent — у стані `S` (sleeping).

Варіант із `wait()` (`zombie_fixed`):

```
PARENT: PID=18517, child=18518
PARENT: child collected, sleeping
$ ps -o pid,ppid,state,cmd --ppid 18517
    PID    PPID S CMD
```

Тут дочірнього process у списку вже немає: parent отримав його exit status, і запис про child було видалено.

Zombie не виконує жодних instructions і не займає CPU. Це лише запис про завершений process, який залишається, поки parent не забере status через `wait()`.

## 11. Process tree для двох `fork()`

**Прогноз:** після двох `fork()` `printf` виконається 4 рази, а після трьох — 8 разів, бо кожен `fork()` подвоює кількість processes.

Результат (`fork2`, виводяться PID і PPID):

```
PID=20617 PPID=1103
PID=20619 PPID=20617
PID=20620 PPID=20617
PID=20621 PPID=20619
```

`printf` спрацював 4 рази, тобто **прогноз підтвердився**.

```
shell (1103)
  └── 20617  (початковий process)
        ├── 20619  (child від першого fork)
        │     └── 20621  (child 20619 від другого fork)
        └── 20620  (child 20617 від другого fork)
```

Після першого `fork()` існує 2 processes, і кожен із них виконує другий `fork()` — разом виходить 4. Для трьох `fork()` програма `fork3` вивела 8 рядків, що теж **збігається з прогнозом**.

## 12. Аналіз `process_runner`

Програма приймає ім'я іншої програми як аргумент, виводить PID parent і викликає `fork()`. У child вона виводить PID і PPID, а потім запускає вказану програму через `execlp`. Parent виводить PID child, чекає на нього через `waitpid()`, визначає, як саме завершився child (`WIFEXITED`, `WIFSIGNALED`), і працює далі. Помилки `fork`, `exec` і `waitpid` обробляються за допомогою `perror`.

Результати:

```
$ ./process_runner date
Parent PID: 21548
Creating child...
Parent: created child with PID 21549
Child PID: 21549
Child PPID: 21548
Executing: date
Sat Nov 14 12:29:49 UTC 2026
Child 21549 completed
Exit status: 0
Parent continues
```

- `./process_runner false` → `Exit status: 1`;
- `./process_runner no_such_program` → child вивів `execlp: No such file or directory` і завершився зі статусом 1, що parent і показав;
- `./process_runner` без аргументу → `Usage: ./process_runner <program>`.

Три фрагменти виводу `strace -f -e trace=process ./process_runner date`:

1. **Створення process:**

```
clone(child_stack=NULL, flags=CLONE_CHILD_CLEARTID|CLONE_CHILD_SETTID|SIGCHLD ..., child_tidptr=...) = 22197
```

2. **Запуск нового program image:**

```
[pid 22197] execve("/usr/bin/date", ["date"], ...) = 0
```

До цього `execlp` по черзі перевіряв каталоги зі змінної `PATH`, і кожна спроба (`/usr/local/bin/date` тощо) закінчувалася `ENOENT (No such file or directory)`, доки не було знайдено `/usr/bin/date`.

3. **Очікування та завершення child:**

```
[pid 22196] wait4(22197, ... <unfinished ...>
[pid 22197] exit_group(0)               = ?
<... wait4 resumed>[{WIFEXITED(s) && WEXITSTATUS(s) == 0}], 0, NULL) = 22197
```

Відповідність функцій і system calls: `fork()` → `clone`, `execlp()` → `execve`, `waitpid()` → `wait4`.

## 13. Відповіді на контрольні питання

1. **Program** — файл із кодом, що зберігається на диску. **Process** — запущений екземпляр програми, який має PID, власний address space і стан.
2. **PID** — унікальний номер, що ідентифікує process.
3. **PPID** — PID батьківського process, який створив цей process.
4. Тому що кожен запуск породжує новий process зі своїм PID (три запуски `process_info` у мене отримали PID 6287, 6288 і 6289).
5. `/proc/PID` відображає внутрішній стан process (name, state, cmdline, maps, exe). Це лише засіб для спостереження, а не сам process.
6. **System call** — звернення програми до kernel з проханням виконати привілейовану операцію (наприклад, `write`).
7. Звичайна функція виконується в user space (як `printf` у бібліотеці), а system call передає керування kernel. Зрештою `printf` викликає `write`.
8. `strace` відстежує system calls, які виконує програма (`write`, `clone`, `execve`, `wait4` та інші).
9. `fork()` створює новий process (child), який є копією поточного.
10. Після одного успішного `fork()` маємо 2 processes.
11. Щоб програма могла зрозуміти, де вона виконується: у child `fork()` повертає 0, а в parent — PID child.
12. Parent отримує PID child.
13. Ні. Після `fork()` у parent і child власні копії змінної: у моєму експерименті в parent було 300, а в child — 200.
14. Тому що virtual address має сенс лише в межах address space конкретного process. Однакове число в parent і child відповідає різним ділянкам пам'яті кожного з них (тема virtual memory).
15. `exec()` замінює програму, яку виконує поточний process, на нову.
16. Ні, process залишається тим самим — змінюється тільки program image.
17. PID лишається незмінним (у моєму експерименті 13156 і до, і після).
18. `wait()` змушує parent дочекатися завершення child і забирає його exit status, щоб child не залишився zombie.
19. **Exit status** — код завершення process (наприклад, 42 у `wait_basic`), за яким можна визначити, чи програма завершилася успішно.
20. **Zombie** — child, який уже завершився, але parent ще не забрав його exit status через `wait()`. У `ps` він позначається станом `Z`.
21. Ні, zombie вже не виконується — він лише займає запис у таблиці processes.
22. **Ready** — process готовий до виконання й очікує на CPU. **Running** — виконується на CPU зараз. **Waiting** — очікує на подію (таймер, I/O) і CPU не потребує. В експерименті `sleep()` дав стан `S (sleeping)` і `%CPU` = 0.0.
23. Після `fork()` parent і child — незалежні processes, і порядок їхнього виконання визначає scheduler. У моїх запусках `PPID` у child іноді дорівнював PID parent, а іноді був 1.
24. Shell працює саме так: через `fork()` створює child, у якому `exec()` запускає введену команду, а сам shell як parent чекає її завершення через `wait()`. Цю модель відтворюють `launcher` і `process_runner`.

## 14. Висновок

У цій лабораторній роботі я розібрався, чим program відрізняється від process: з одного executable ОС може створити кілька processes з різними PID. За допомогою `/proc` і `strace` я спостерігав стан процесів і system calls, які вони виконують: `printf` у підсумку приводить до `write`, `fork()` — до `clone`, `exec()` — до `execve`, `wait()` — до `wait4`. Експеримент `fork_memory` показав, що parent і child мають окремі address spaces, хоча адреси змінних у них однакові. На прикладі `exec()` я переконався, що PID зберігається, а програма змінюється. Експеримент із zombie пояснив, чому parent повинен викликати `wait()`. Мої прогнози щодо `fork_memory`, а також двох і трьох `fork()` збіглися з результатами, і експерименти їх підтвердили.