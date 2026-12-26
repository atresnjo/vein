// Prints a table from result files: Vein's (compare.jsonl, or the VEINBENCH lines of a log) and Blood Native's
// (examples/bench/results/*.jsonl). Each cell is the median over runs of each run's median, then the range of the run
// medians and the number of runs. The best median of a row is marked with *.
//
//   node apps/compare/report.mjs results/*.jsonl vein.log
import { readFileSync } from 'node:fs'

const median = (values) => {
  const v = [...values].sort((a, b) => a - b)
  const m = Math.floor(v.length / 2)
  return v.length % 2 ? v[m] : (v[m - 1] + v[m]) / 2
}
const number = (s) => (typeof s === 'number' ? s : (s.shown ?? s.fresh / s.seconds))

const runs = []
for (const file of process.argv.slice(2)) {
  for (let line of readFileSync(file, 'utf8').split('\n')) {
    const at = line.indexOf('VEINBENCH {')
    if (at >= 0) line = line.slice(at + 10)
    if (!line.startsWith('{')) continue
    runs.push(JSON.parse(line))
  }
}

const table = new Map()
const subjects = []
for (const { label, subject, samples } of runs) {
  if (!subjects.includes(subject)) subjects.push(subject)
  for (const name of new Set(samples.map(([n]) => n))) {
    if (name === 'views') continue
    const key = `${label}: ${name}`
    if (!table.has(key)) table.set(key, {})
    const row = table.get(key)
    ;(row[subject] ??= []).push(median(samples.filter(([n]) => n === name).map(([, s]) => number(s))))
  }
}

const head = ['', ...subjects]
console.log(head.map((h, i) => (i ? h.padStart(26) : h.padEnd(24))).join(''))
for (const [name, row] of table) {
  const fps = name.includes('fps')
  const best = (fps ? Math.max : Math.min)(...subjects.filter((s) => row[s]).map((s) => median(row[s])))
  const cell = (s) => {
    const v = row[s]
    if (!v) return ''
    const d = fps ? 0 : 1
    const m = median(v)
    return `${m === best && subjects.length > 1 ? '*' : ''}${m.toFixed(d)} (${Math.min(...v).toFixed(d)}-${Math.max(...v).toFixed(d)}) n${v.length}`
  }
  console.log(name.padEnd(24) + subjects.map((s) => cell(s).padStart(26)).join(''))
}
