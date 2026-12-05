class AppMenu {
 public:
  void RunMenu(views::MenuButtonController* host);
  [[nodiscard]] void RunMenu(views::MenuButtonController* host, int flags);
};
