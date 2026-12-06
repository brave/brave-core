class Navigator {
 public:
  void Navigate(const GURL& url);
  void Navigate(const GURL& url, int flags);
  bool CanGoBack() const;
};
