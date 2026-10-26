# Документация Aim Trainer

Что где. Правила работы — [`CLAUDE.md`](../CLAUDE.md); старшинство
документов — там же, «Источник истины».

| вопрос | документ |
|---|---|
| что решено и почему | [`direction/DECISIONS.md`](direction/DECISIONS.md) |
| что задумано: замысел продукта, конструктор ситуаций, нейросеть, рынок (мысли со стороны — не решения) | [`DESIGN.md`](DESIGN.md) |
| какие этапы и в каком состоянии | [`ROADMAP/ROADMAP.md`](../ROADMAP/ROADMAP.md) |
| что не закончено, вопросы автору | [`TODO.md`](../TODO.md) |
| как устроена программа: слои, логика замера, ввод, главный цикл, окно и поле замера, экраны, язык, темы, файлы | [`ARCHITECTURE.md`](ARCHITECTURE.md) |
| как устроена Pascal-версия (архив) и среда PascalABC.NET | [`archive/pascal/ARCHITECTURE.md`](../archive/pascal/ARCHITECTURE.md) |
| как проверить правку руками: сценарии C++-версии, прогоны в сессии | [`MANUAL_CHECKS.md`](MANUAL_CHECKS.md) |
| как собрать C++-версию у автора и в сессии, пресеты, тесты, эталон | [`BUILD.md`](BUILD.md) |
| перенос на C++: что где, сверка с эталоном, поведение, которое легко потерять | [`PORTING.md`](PORTING.md) |
| выбор библиотеки: замерщики ввода, как их прогнать и читать журналы | [`LIB_PROBES.md`](LIB_PROBES.md) |
| зачем правила и откуда | [`PROCESS.md`](PROCESS.md) |
| откуда код и на каком основании | [`PROVENANCE.md`](PROVENANCE.md) |
| скорость реакции и здоровье: что замер может отражать, нормы, точность на ПК, предложенный метод «Здоровья» (D-71) | [`research/REACTION_HEALTH.md`](research/REACTION_HEALTH.md) |
| пределы скорости реакции, проверка цифр переписки с ChatGPT, что программа видит из задержек монитора и мыши (D-75, D-76) | [`research/REACTION_LIMITS.md`](research/REACTION_LIMITS.md) |
| вехи истории | [`CHANGELOG.md`](CHANGELOG.md) |
| отзывы со стороны об улучшении пользовательского опыта, 26 октября 2026 — дословно, не решения (D-112) | [`reviews/UX_2026-10-26_ChatGPT.md`](reviews/UX_2026-10-26_ChatGPT.md), [`reviews/UX_2026-10-26_Grok.md`](reviews/UX_2026-10-26_Grok.md) |
| аудит и ревью 13 октября 2026 — Pascal-версия | [`audits/PROJECT_AUDIT.md`](audits/PROJECT_AUDIT.md) |
| аудит 16 октября 2026 — C++-версия: интерфейс, производительность, смысл тренажёра, код | [`audits/CPP_AUDIT.md`](audits/CPP_AUDIT.md) |
| описание для игрока | [`README.md`](../README.md) — витрина, не источник истины (D-06) |

Проверка документов: `python3 tools/check_docs.py`; перевода интерфейса —
`python3 tools/check_lang.py` (D-54); C++-версии — `tools/check_cpp.sh`
(D-25), в неё входят обе.
