$checks = 0
$failures = 0

def check(desc)
  $checks += 1
  if yield
    print "."
  else
    $failures += 1
    puts "\nFAIL: #{desc}"
  end
rescue => e
  $failures += 1
  puts "\nERROR: #{desc}: #{e.class}: #{e.message}"
end

def finish
  puts
  puts "#{$checks} checks, #{$failures} failures"
  exit($failures.zero? ? 0 : 1)
end
