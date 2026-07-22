export function registerLayoutMenuListener(eventTarget, onCommand) {
  const handler = event => onCommand(event.detail);
  eventTarget.addEventListener("sys-mon-layout-menu", handler);
  return () => eventTarget.removeEventListener("sys-mon-layout-menu", handler);
}
