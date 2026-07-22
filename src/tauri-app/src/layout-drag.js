export function findInsertionTarget(cards, pointerY) {
  return cards.find(card => {
    const bounds = card.getBoundingClientRect();
    return pointerY < bounds.top + bounds.height / 2;
  }) || null;
}

export function findDropColumn(documentRoot, pointerX, pointerY) {
  const target = documentRoot.elementFromPoint(pointerX, pointerY);
  return target?.closest?.(".column") || null;
}

export function moveCardInColumns(columns, cardId, targetColumn, targetIndex) {
  if (!Array.isArray(columns) || !Array.isArray(columns[targetColumn])) {
    return null;
  }
  const cardExists = columns.some(column => column.includes(cardId));
  if (!cardExists) return null;

  const moved = columns.map(column => column.filter(id => id !== cardId));
  const destination = moved[targetColumn];
  const index = Math.max(0, Math.min(targetIndex, destination.length));
  destination.splice(index, 0, cardId);
  return moved;
}
