java.type("FuseboxCoordinator",
    java.method("onTemplateURLServiceChanged", prepend = """if (!mTemplateUrlService.hasNativeService()) {
    return;
}"""),
)
