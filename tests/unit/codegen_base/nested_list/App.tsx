// Lists inside lists, end to end (docs/design/compiler-node-state.md section 6): the runtime test
// compiles this file with the real front end and drives the generated page.
import { useState } from 'react';

type Cell = { id: string; label: string; hot: boolean };
type Group = { id: string; title: string; cells: Cell[]; marks: string[] };
type Task = { id: string; owner: string; text: string };

// Keeps state, so the test can tell whether a row's instance followed its key.
function Counter({ name, onPick }: { name: string; onPick: () => void }) {
  const [count, setCount] = useState(0);
  return (
    <button
      onClick={() => {
        setCount(count + 1);
        onPick();
      }}
    >
      <span>{name}={count}</span>
    </button>
  );
}

function Board() {
  const [groups, setGroups] = useState<Group[]>([]);
  const [tasks, setTasks] = useState<Task[]>([]);
  const [suffix, setSuffix] = useState('');
  const [last, setLast] = useState('');
  const [picked, setPicked] = useState('');
  return (
    <div>
      {groups.map((group, g) => (
        <section key={group.id}>
          <h2>{group.title}</h2>
          <ul>
            {group.cells.map((cell, c) => (
              <li
                key={cell.id}
                className={cell.hot ? 'hot' : 'cold'}
                onClick={() => setLast(`${group.id}/${cell.id}/${g}/${c}`)}
              >
                <span>{group.title}:{cell.label}{suffix}</span>
                <Counter name={cell.id} onPick={() => setPicked(`${group.id}+${cell.id}+${c}`)} />
                {cell.hot && <em>{group.id} hot</em>}
              </li>
            ))}
          </ul>
          <ol>
            {tasks.filter((task) => task.owner === group.id).map((task) => (
              <li key={task.id}>
                <span>{group.id}+{task.text}</span>
              </li>
            ))}
          </ol>
        </section>
      ))}
      <p aria-label={picked}>{last}</p>
    </div>
  );
}

// Stateless rows, so the outer list is windowed; its rows still hold lists.
function Grid() {
  const [groups, setGroups] = useState<Group[]>([]);
  return (
    <div>
      {groups.map((group) => (
        <div key={group.id}>
          <h3>{group.title}</h3>
          {group.marks.map((mark, month) => (
            <em key={month} className={month === 1 ? 'now' : 'other'}>
              {mark}{month + 1}
            </em>
          ))}
          {group.cells.map((cell) => (
            <span key={cell.id}>{cell.label}</span>
          ))}
        </div>
      ))}
    </div>
  );
}

// A virtual collection whose item template holds a list.
function Rows() {
  const [groups, setGroups] = useState<Group[]>([]);
  return (
    <VirtualList itemSize={24}>
      {groups.map((group) => (
        <div key={group.id}>
          {group.cells.map((cell) => (
            <Counter key={cell.id} name={cell.id} onPick={() => setGroups([])} />
          ))}
        </div>
      ))}
    </VirtualList>
  );
}

// A presence-controlled outer list whose rows hold component instances in an inner list.
function Fading() {
  const [groups, setGroups] = useState<Group[]>([]);
  return (
    <div>
      <AnimatePresence>
        {groups.map((group) => (
          <div key={group.id}>
            {group.cells.map((cell) => (
              <Counter key={cell.id} name={cell.id} onPick={() => setGroups([])} />
            ))}
          </div>
        ))}
      </AnimatePresence>
    </div>
  );
}

export default function App() {
  return (
    <div>
      <Board />
      <Grid />
      <Rows />
      <Fading />
    </div>
  );
}
