import { route, php, ui } from 'triad';

route('greetUpper', async (args) => {
  const msg = await php.greet(args);
  ui.emit('greeted', { name: args.name || 'World' });
  return String(msg).toUpperCase();
});

route('pingLocal', async (args) => {
  return { ok: true, seq: args.seq ?? 0 };
});
