class AppMenu {
 public:
  virtual void RunMenu(views::MenuButtonController* host);
  [[nodiscard]] virtual void RunMenu(views::MenuButtonController* host, int flags);
};
