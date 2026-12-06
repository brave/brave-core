int Pick(bool flag) {
  if (flag) return 1;
  if (!flag)
    return 2;
  Log(); Flush();
  return 0;
}
