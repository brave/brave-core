def build():
  return ['a']


class Widget:

  @property
  def value(self):
    return self._value

  @value.setter
  def value(self, value):
    self._value = value

  def render(self):
    paint('red')
