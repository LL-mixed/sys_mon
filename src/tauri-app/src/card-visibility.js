export const DASHBOARD_CARDS = [
  ["cpu", "CPU"],
  ["memory", "Memory"],
  ["gpu", "GPU"],
  ["temperature", "Temperature"],
  ["disks", "Disks"],
  ["battery", "Battery"],
  ["fans", "Fans"],
  ["codex", "Codex"],
  ["glm", "GLM Coding Plan"],
  ["kimi", "Kimi Coding"],
  ["load", "Load Average"],
  ["processes", "Top Processes"],
  ["network", "Network"],
  ["ports", "Ports"],
];

const CARD_IDS = new Set(DASHBOARD_CARDS.map(([id]) => id));

export function normalizeHiddenCards(hiddenCards) {
  return [...new Set(hiddenCards || [])].filter(cardId => CARD_IDS.has(cardId));
}

export function setCardVisible(hiddenCards, cardId, visible) {
  const hidden = new Set(normalizeHiddenCards(hiddenCards));
  if (!CARD_IDS.has(cardId)) return [...hidden];
  if (visible) hidden.delete(cardId);
  else hidden.add(cardId);
  return [...hidden];
}
