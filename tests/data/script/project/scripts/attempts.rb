# Requires a name, from the roots or beside this file, and gives back the
# message of the LoadError it raised; nil when it raised none.
module Attempts
  def self.required(name)
    begin
      require(name)
    rescue LoadError => error
      return error.message
    end
    return nil
  end

  def self.relative(name)
    begin
      require_relative(name)
    rescue LoadError => error
      return error.message
    end
    return nil
  end
end
