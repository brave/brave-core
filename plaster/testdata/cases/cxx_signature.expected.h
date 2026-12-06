class Navigator {
 public:
  void Navigate(const GURL& url);
  virtual void Navigate(const GURL& url, int flags);
  bool CanGoBack() const;
};
