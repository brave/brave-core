# A factory replaces `std::make_unique<Delegate>`, not `new Delegate`.
cxx.construction("Delegate", factory = "CreateBraveDelegate")
