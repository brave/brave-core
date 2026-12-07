# The top-level list, not the parameter of the same name.
json5.list(
    "data",
    # After the comments opening the list, in order.
    prepend = ['{\n  name: "BraveFirst",\n}', '{\n  name: "BraveSecond",\n}'],
    append = '{\n  name: "BraveLast",\n  public: true,\n}',
)
