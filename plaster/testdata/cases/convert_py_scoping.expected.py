def build():
  return ['a', 'b']


class Widget:

  @property
  def value(self):
    return self._value

  @value.setter
  def value(self, value):
    self._value = value + 1

  def render(self):
    paint('brave')
