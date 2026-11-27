# Описание алгоритмов ядра ProcessWeaver

## 1. Реконструкция процесса As-Is (Hybrid Heuristic Miner)
Алгоритм строит ориентированный граф прямого следования (Directly-Follows Graph) по трассам `EventLog` и вычисляет метрику направленной зависимости:
$$a \Rightarrow_W b = \frac{|a >_W b| - |b >_W a|}{|a >_W b| + |b >_W a| + 1}$$

- **Параллельные ветви ($a \parallel b$):** Если оба направления $|a >_W b| \ge 2$ и $|b >_W a| \ge 2$, а коэффициент асимметрии $\frac{||a>b| - |b>a||}{|a>b| + |b>a|} \le 0.65$, пара помечается как параллельная (в проектах `ReviewRequested || CIPassed`).
- **Циклы доработок (Rework Loops):** Самопетли ($a \to a$) и обратные переходы `ReviewRejected -> FixApplied -> ReviewRequested`.
- **Альтернативные ветви (XOR):** Узлы с числом исходящих рёбер $> 1$, не являющихся параллельными.

```cpp
// Псевдокод реконструкции графа As-Is
for (const auto& [case_id, trace] : log.group_by_case()) {
  for (size_t i = 0; i + 1 < trace.size(); ++i) {
    dfg_counts[trace[i].activity][trace[i + 1].activity]++;
  }
}
for (auto& [a, targets] : dfg_counts) {
  for (auto& [b, ab] : targets) {
    int ba = dfg_counts[b][a];
    double dep = double(ab - ba) / double(ab + ba + 1);
    bool parallel = (a != b && ab >= 2 && ba >= 2 && std::abs(ab - ba) / double(ab + ba) <= 0.65);
    bool rework = (a == b || is_rework_pair(a, b));
    graph.edges.push_back({a, b, ab, dep, parallel, rework, !parallel && targets.size() > 1});
  }
}
```

## 2. Две авторские метрики процесса
1. **Индекс турбулентности доработок ($RTI$):**
   $$RTI = \frac{\sum_{c \in C} r_c \cdot w_{\text{crit}}(c)}{|C| \cdot \max(1, \bar{L}/8)}$$
   где $r_c$ — количество событий доработки (`ReviewRejected`, `FixApplied`) в кейсе $c$, $w_{\text{crit}}(c) \in \{1.0, 1.5\}$ — вес критичности затронутого модуля, $\bar{L}$ — средняя длина трассы. Значение $RTI < 0.35$ указывает на стабильный поток, $RTI > 1.0$ — на каскадную нестабильность в критических модулях.
2. **Коэффициент дисбаланса очереди ревью ($RQS$):**
   $$RQS = \frac{P_{90}(W_{\text{rev}}) - P_{50}(W_{\text{rev}})}{P_{50}(W_{\text{rev}}) + 0.5} \cdot \left(1 + \frac{\sigma(\text{load}_{\text{rev}})}{\mu(\text{load}_{\text{rev}})}\right)$$
   Отражает тяжесть «хвоста» задержек код-ревью, усиленную неравномерностью загрузки ревьюеров.

## 3. Проверка соответствия (Token Replay + 9 Правил + Severity Scale)
Для каждой трассы вычисляется воспроизводимость токенов:
$$F = \frac{1}{2}\left(1 - \frac{\text{missing}}{\text{produced}}\right) + \frac{1}{2}\left(1 - \frac{\text{remaining}}{\text{produced}}\right)$$
Шкала критичности нарушений (0–100):
$$S = \min\left(100,\; \text{BaseWeight}(r) \cdot M_{\text{module}} \cdot (1 + 0.15 \cdot \min(k - 1, 3))\right)$$
где $M_{\text{module}} = 1.25$ для критических модулей (`BillingLedger`, `AuthSecurity`, `TelemetryIngest`).

## 4. Дискретно-событийная симуляция (DES)
Моделирование очереди ревью и CI/Review-гейтов выполняется с помощью мин-кучи `std::priority_queue<SimEvent, ..., std::greater<SimEvent>>` и детерминированного генератора `std::mt19937_64(seed)`. Фиксированный `seed` гарантирует 100% повторяемость результатов.
