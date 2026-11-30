begin
  require("nowhere")
rescue LoadError => error
  $load_error = error.message
end
