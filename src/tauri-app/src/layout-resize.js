export const MIN_CARD_HEIGHT = 52;
export const MAX_CARD_HEIGHT = 1600;

export function clampCardHeight(height) {
  return Math.min(
    MAX_CARD_HEIGHT,
    Math.max(MIN_CARD_HEIGHT, Math.round(height)),
  );
}

export function resizedCardHeight(startHeight, startY, pointerY) {
  return clampCardHeight(startHeight + pointerY - startY);
}

export function isCardResizeHandle(bounds, pointerY, handleHeight = 12) {
  return pointerY >= bounds.bottom - handleHeight && pointerY <= bounds.bottom;
}

export function updateCardHeight(heights, columnCount, cardId, height) {
  const layoutKey = String(columnCount);
  const updated = {
    ...heights,
    [layoutKey]: { ...(heights?.[layoutKey] || {}) },
  };
  if (height === null) {
    delete updated[layoutKey][cardId];
  } else {
    updated[layoutKey][cardId] = clampCardHeight(height);
  }
  return updated;
}
