export function remainingUsagePresentation(rawUsedPercent) {
  const parsed = Number(rawUsedPercent);
  const used = Math.max(
    0,
    Math.min(100, Number.isFinite(parsed) ? parsed : 0),
  );
  return {
    usedPercent: Number(used.toFixed(1)),
    remainingPercent: Number((100 - used).toFixed(1)),
  };
}
