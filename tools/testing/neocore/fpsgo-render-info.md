# Reading FPSGO queue timestamps on RMX3357

The MT6893 build uses `fpsgo_v3_topology`. The header of `/sys/kernel/fpsgo/common/render_info` lists `FRAME_L`, but `render_info_show()` emits no value for it. The active rows have this layout:

```text
PID NAME TGID TYPE API BufferID ENQ_L ENQ_S ENQ_E DEQ_L DEQ_S DEQ_E (HWUI,UX)
```

Read the six decimal times after the hexadecimal buffer ID in nanoseconds: enqueue length, start and end, then dequeue length, start and end. The first number is **not** a frame duration. Neither queue-to-queue time nor CPU runtime appears in the row.

`NAME` can contain spaces. Read from the right and skip `linger` and `HWUI:` records. The whole file is capped at 1023 bytes of text, including the header. Discard a partial final line and treat missing rows as unknown.

For a smoke check, try scrolling a visible settings list. A game is not required by the queue handler. The composer requires a queue to SurfaceFlinger. Look for an active EGL row (`TYPE=0`, `API=1`) whose enqueue end advances. Check that the start is positive, the end is no earlier and the length equals end minus start. A snapshot can catch the next start before its matching end.

An advancing timestamp shows queue activity only. Reads can miss submissions, and IDs can be reused. Do not count frames, infer displayed FPS or claim CPU boosting from these snapshots.

## Русский

В MT6893 используется `fpsgo_v3_topology`. В заголовке `/sys/kernel/fpsgo/common/render_info` указано поле `FRAME_L`, которого нет в выводе `render_info_show()`. После шестнадцатеричного `BufferID` идут шесть значений в наносекундах: длительность, начало и конец постановки в очередь, затем длительность, начало и конец извлечения из очереди. Время между постановками и процессорное время здесь не выводятся.

В имени потока могут быть пробелы. Читайте поля справа налево; пропускайте строки `linger` и `HWUI:`. Вывод ограничен 1023 байтами вместе с заголовком. Неполную последнюю строку отбросьте; если строки нет, состояние неизвестно.

Для быстрой проверки достаточно прокрутить видимый список настроек. У активной строки EGL (`TYPE=0`, `API=1`) должна продвигаться метка `ENQ_E`. При согласованной паре `ENQ_S > 0`, `ENQ_E >= ENQ_S` и `ENQ_L = ENQ_E - ENQ_S`. Снимок может захватить начало следующего события до его окончания. Движение отметки означает только активность очереди, а не показ кадров, FPS или ускорение CPU.
